/**
 * WebSerial transport for ESP32-S3 Motodrive TMC5160 firmware,
 * plus an offline SixPoint physics simulator for instant UI preview.
 */
export class MotorTransport {
  constructor({ onTelemetry, onConfig, onAutoTune, onAt2, onWarn, onLog, onConnectionChange }) {
    this.onTelemetry = onTelemetry;
    this.onConfig = onConfig;
    this.onAutoTune = onAutoTune;
    this.onAt2 = onAt2;
    this.onWarn = onWarn;
    this.onLog = onLog;
    this.onConnectionChange = onConnectionChange;

    this.port = null;
    this.reader = null;
    this.writer = null;
    this.connected = false;
    this.simActive = false;
    this.readAbort = false;
    this.lineBuf = '';

    // Offline simulation state (mirrors ESP32 firmware telemetry schema)
    this.simTimer = null;
    this.sim = {
      ch: 0,
      en: true,
      hwEn: true,
      dirInvert: false,
      mode: 'pos',
      posDeg: 0,
      targetDeg: 0,
      velRpm: 0,
      targetVelRpm: 0,
      vmaxRpm: 120,
      v1Rpm: 40,
      a1Rps2: 1.5,
      amaxRps2: 4.0,
      dmaxRps2: 4.0,
      d1Rps2: 1.5,
      runMa: 1200,
      holdMa: 500,
      stealthEnabled: true,
      stealthSwitchRpm: 120,
      msteps: 256,
      intpol: true,
      tpfd: 4,
      ofsAuto: 34,
      gradAuto: 18,
      fault: false,
      stall: false,
    };
  }

  async connectSerial() {
    if (!('serial' in navigator)) {
      this._log('错误：当前浏览器不支持 WebSerial API，请使用 Chrome 或 Edge 浏览器。');
      return false;
    }
    if (this.simActive) {
      this.stopSimulation();
    }

    try {
      this.port = await navigator.serial.requestPort();
      await this.port.open({ baudRate: 115200 });
      this.connected = true;
      this.readAbort = false;

      const encoder = new TextEncoderStream();
      this.writableClosed = encoder.readable.pipeTo(this.port.writable);
      this.writer = encoder.writable.getWriter();

      this.onConnectionChange('serial');
      this._log('[WebSerial] 已连接 115200 bps，开启 100ms JSON 遥测流...');
      this._startReadLoop();

      // Give ESP32 a moment, then sync active config & start 100ms JSON telemetry stream
      setTimeout(() => {
        this.sendCommand('config');
        this.sendCommand('stream 100');
        this.sendCommand('status');
      }, 250);
      return true;
    } catch (err) {
      this._log(`[WebSerial] 连接取消或失败: ${err.message}`);
      return false;
    }
  }

  async disconnectSerial() {
    this.readAbort = true;
    try {
      if (this.writer) {
        await this.sendCommand('stream 0');
        this.writer.releaseLock();
        this.writer = null;
      }
      if (this.reader) {
        await this.reader.cancel();
        this.reader.releaseLock();
        this.reader = null;
      }
      if (this.port) {
        await this.port.close();
        this.port = null;
      }
    } catch (_) {
      // Ignore close race errors
    }
    this.connected = false;
    this.onConnectionChange('none');
    this._log('[WebSerial] 已断开串口连接。');
  }

  async _startReadLoop() {
    const decoder = new TextDecoderStream();
    this.readableClosed = this.port.readable.pipeTo(decoder.writable);
    this.reader = decoder.readable.getReader();

    try {
      while (!this.readAbort) {
        const { value, done } = await this.reader.read();
        if (done) break;
        if (value) {
          this._consumeChunk(value);
        }
      }
    } catch (err) {
      if (!this.readAbort) {
        this._log(`[WebSerial] 读取中断: ${err.message}`);
      }
    } finally {
      if (this.connected && !this.readAbort) {
        await this.disconnectSerial();
      }
    }
  }

  _consumeChunk(chunk) {
    this.lineBuf += chunk;
    const lines = this.lineBuf.split(/\r?\n/);
    this.lineBuf = lines.pop() || '';
    for (const raw of lines) {
      const line = raw.replace(/^>\s*/, '').trim();
      if (!line) continue;

      if (line.startsWith('{') && line.endsWith('}')) {
        try {
          const obj = JSON.parse(line);
          if (obj.type === 'telemetry') {
            this.onTelemetry(obj);
            continue;
          }
          if (obj.type === 'config') {
            if (this.onConfig) this.onConfig(obj);
            continue;
          }
          if (obj.type === 'autotune') {
            if (this.onAutoTune) this.onAutoTune(obj);
            this._log(`< ${line}`);
            continue;
          }
          if (obj.type === 'at2') {
            if (this.onAt2) this.onAt2(obj);
            this._log(`< ${line}`);
            continue;
          }
          if (obj.warn) {
            this._log(`[WARN] ${obj.warn}`);
            if (this.onWarn) this.onWarn(obj.warn);
          } else {
            this._log(`< ${line}`);
          }
          continue;
        } catch (_) {
          // Fall through to plain log
        }
      }
      this._log(line);
    }
  }

  async sendCommand(cmd) {
    const clean = cmd.trim();
    if (!clean) return;

    if (this.connected && this.writer) {
      this._log(`> ${clean}`);
      try {
        await this.writer.write(`${clean}\n`);
      } catch (err) {
        this._log(`[TX Error] ${err.message}`);
      }
    } else if (this.simActive) {
      this._log(`[SIM] > ${clean}`);
      this._handleSimCommand(clean);
    } else {
      this._log(`[离线] 未连接串口，可先点击右上角「模拟演示」体验 3D 效果。`);
    }
  }

  startSimulation() {
    if (this.connected) return;
    this.simActive = true;
    this.onConnectionChange('sim');
    this._log('[SIM] 模拟演示模式已启动（本地 SixPoint 运动物理仿真）。');

    const dt = 0.05; // 20 Hz telemetry
    this.simTimer = setInterval(() => this._stepSim(dt), dt * 1000);
  }

  stopSimulation() {
    if (this.simTimer) {
      clearInterval(this.simTimer);
      this.simTimer = null;
    }
    this.simActive = false;
    if (!this.connected) {
      this.onConnectionChange('none');
    }
    this._log('[SIM] 已退出模拟演示模式。');
  }

  _handleSimCommand(cmd) {
    const parts = cmd.split(/\s+/);
    let idx = 0;
    if (parts[0] === 'ch' && parts.length >= 3) {
      this.sim.ch = parseInt(parts[1], 10) || 0;
      idx = 2;
    }
    const op = parts[idx];
    const a1 = parts[idx + 1];
    const a2 = parts[idx + 2];
    const a3 = parts[idx + 3];

    switch (op) {
      case 'hw_en':
      case 'enpin':
        this.sim.hwEn = Number(a1) !== 0;
        if (!this.sim.hwEn) this.sim.velRpm = 0;
        break;
      case 'enable':
        this.sim.en = Number(a1) !== 0;
        if (!this.sim.en) this.sim.velRpm = 0;
        break;
      case 'dir':
        this.sim.dirInvert = Number(a1) !== 0;
        break;
      case 'deg':
        this.sim.mode = 'pos';
        this.sim.targetDeg = parseFloat(a1) || 0;
        break;
      case 'degrel':
        this.sim.mode = 'pos';
        this.sim.targetDeg = this.sim.posDeg + (parseFloat(a1) || 0);
        break;
      case 'vel': {
        const rpm = parseFloat(a1) || 0;
        this.sim.mode = rpm >= 0 ? 'vel+' : 'vel-';
        this.sim.targetVelRpm = rpm;
        break;
      }
      case 'stop':
        this.sim.mode = 'vel+';
        this.sim.targetVelRpm = 0;
        break;
      case 'estop':
        this.sim.en = false;
        this.sim.hwEn = false;
        this.sim.velRpm = 0;
        this.sim.targetVelRpm = 0;
        this.sim.mode = 'hold';
        break;
      case 'zero':
        this.sim.posDeg = 0;
        this.sim.targetDeg = 0;
        this.sim.velRpm = 0;
        break;
      case 'current':
        this.sim.runMa = parseInt(a1, 10) || 1200;
        this.sim.holdMa = parseInt(a2, 10) || Math.round(this.sim.runMa / 2);
        break;
      case 'preset':
        if (a1 === 'silent') {
          this.sim.stealthEnabled = true;
          this.sim.stealthSwitchRpm = 0;
          this.sim.vmaxRpm = 90;
        } else if (a1 === 'dynamic') {
          this.sim.stealthEnabled = false;
          this.sim.vmaxRpm = 300;
        } else {
          this.sim.stealthEnabled = true;
          this.sim.stealthSwitchRpm = 120;
          this.sim.vmaxRpm = 120;
        }
        break;
      case 'ramp':
        this.sim.vmaxRpm = parseFloat(a1) || 120;
        this.sim.a1Rps2 = parseFloat(a2) || 1.5;
        this.sim.v1Rpm = parseFloat(a3) || 40;
        this.sim.amaxRps2 = parseFloat(parts[idx + 4]) || 4.0;
        this.sim.dmaxRps2 = parseFloat(parts[idx + 5]) || 4.0;
        this.sim.d1Rps2 = parseFloat(parts[idx + 6]) || 1.5;
        break;
      case 'stealth':
        this.sim.stealthEnabled = Number(a1) !== 0;
        this.sim.stealthSwitchRpm = parseFloat(a2) || 0;
        break;
      case 'at1':
        this.sim.ofsAuto = 28 + Math.floor(Math.random() * 14);
        this._log(`< {"ok":true,"pwm_ofs_auto":${this.sim.ofsAuto}}`);
        break;
      case 'at2':
        this.sim.ofsAuto = 30 + Math.floor(Math.random() * 12);
        this.sim.gradAuto = 16 + Math.floor(Math.random() * 20);
        if (this.onAt2) {
          this.onAt2({ ok: true, pwm_ofs_auto: this.sim.ofsAuto, pwm_grad_auto: this.sim.gradAuto });
        }
        break;
      case 'autotune': {
        const r = parseFloat(a1) || 1.0;
        const l = parseFloat(a2) || 3.0;
        const tq = parseFloat(a3) || 0.1;
        const iRated = parseFloat(parts[idx + 4]) || 1.0;
        let iRun = parseFloat(parts[idx + 5]) || 0.6;
        let clamped = false;
        if (iRun > iRated * 1.05) {
          iRun = Number((iRated * 0.8).toFixed(2));
          clamped = true;
        }
        const iHold = Math.min(iRun, parseFloat(parts[idx + 6]) || iRun * 0.35);
        const volts = parseFloat(parts[idx + 7]) || 24;
        const goal = parts[idx + 8] || 'auto';
        const sizeMm = parseInt(parts[idx + 9], 10) || 57;
        this.sim.runMa = Math.round(iRun * 1000);
        this.sim.holdMa = Math.round(iHold * 1000);
        const cbemf = tq / (2 * iRated);
        const ofsEff = Math.max(1, Math.min(254, Math.ceil((374 * r * iRun) / volts)));
        const grad = Math.max(1, Math.min(255, Math.ceil((cbemf * 2 * Math.PI * 12e6 * 1.46) / (volts * 256 * 200))));
        const maxRpm = Number((((12e6 * (255 - ofsEff)) / (grad * 65536 * 200)) * 60).toFixed(1));
        this.sim.ofsAuto = ofsEff;
        this.sim.gradAuto = grad;
        this.sim.stealthEnabled = goal !== 'perf';
        this.sim.stealthSwitchRpm = goal === 'silent' ? 0 : (sizeMm <= 35 ? 240 : Math.min(120, Math.max(35, Math.round(maxRpm * 0.75))));
        if (this.onAutoTune) {
          this.onAutoTune({
            ok: true,
            size_mm: sizeMm,
            run_ma: this.sim.runMa,
            hold_ma: this.sim.holdMa,
            clamped,
            at1: true,
            tbl: sizeMm <= 35 ? 1 : 2,
            toff: 3,
            hstrt: Math.min(7, Math.max(1, Math.round(4 / Math.max(0.5, l) * 2))),
            hend: 2,
            tpfd: sizeMm <= 35 ? 2 : 4,
            pwm_freq: sizeMm <= 35 ? 1 : 0,
            pwm_ofs: ofsEff,
            pwm_grad: grad,
            ofs_auto: ofsEff,
            grad_auto: grad,
            max_pwm_rpm: maxRpm,
            switch_rpm: this.sim.stealthSwitchRpm,
          });
        }
        break;
      }
      case 'mres':
        this.sim.msteps = parseInt(a1, 10) || 256;
        if (a2 !== undefined) this.sim.intpol = Number(a2) !== 0;
        break;
      case 'tpfd':
        this.sim.tpfd = parseInt(a1, 10) || 4;
        break;
      case 'clear':
        this.sim.fault = false;
        this.sim.stall = false;
        break;
      default:
        break;
    }
  }

  _stepSim(dt) {
    const s = this.sim;
    const signDir = s.dirInvert ? -1 : 1;

    if (!s.en || !s.hwEn) {
      s.velRpm *= 0.8;
      if (Math.abs(s.velRpm) < 0.2) s.velRpm = 0;
    } else if (s.mode === 'pos') {
      const errDeg = s.targetDeg - s.posDeg;
      const absErr = Math.abs(errDeg);
      if (absErr < 0.15 && Math.abs(s.velRpm) < 2) {
        s.posDeg = s.targetDeg;
        s.velRpm = 0;
      } else {
        const dir = Math.sign(errDeg);
        // SixPoint-style two-stage accel/decel approximation
        const decelRps2 = Math.abs(s.velRpm) < s.v1Rpm ? s.d1Rps2 : s.dmaxRps2;
        const accelRps2 = Math.abs(s.velRpm) < s.v1Rpm ? s.a1Rps2 : s.amaxRps2;
        const stopDistDeg = ((s.velRpm / 60) ** 2 / (2 * Math.max(0.2, decelRps2))) * 360;
        let desiredRpm = dir * s.vmaxRpm;
        if (absErr <= stopDistDeg * 1.15) {
          desiredRpm = dir * Math.min(s.vmaxRpm, Math.sqrt(2 * decelRps2 * (absErr / 360)) * 60);
        }
        const maxDeltaRpm = accelRps2 * 60 * dt;
        const dv = desiredRpm - s.velRpm;
        s.velRpm += Math.max(-maxDeltaRpm, Math.min(maxDeltaRpm, dv));
        s.posDeg += (s.velRpm / 60) * 360 * dt;
      }
    } else {
      const maxDeltaRpm = s.amaxRps2 * 60 * dt;
      const dv = s.targetVelRpm - s.velRpm;
      s.velRpm += Math.max(-maxDeltaRpm, Math.min(maxDeltaRpm, dv));
      s.posDeg += (s.velRpm / 60) * 360 * dt;
    }

    const absRpm = Math.abs(s.velRpm);
    const stealthActive = s.stealthEnabled && (s.stealthSwitchRpm === 0 || absRpm <= s.stealthSwitchRpm);
    const moving = absRpm > 0.3;
    const powered = s.en && s.hwEn;
    const rmsMa = powered ? (moving ? s.runMa : s.holdMa) : 0;
    const sg = moving ? Math.max(80, Math.min(920, Math.round(680 - absRpm * 1.2 + Math.sin(Date.now() / 220) * 28))) : 0;
    const usteps = Math.round((s.posDeg / 360) * 51200);
    const targetUsteps = Math.round((s.targetDeg / 360) * 51200);

    this.onTelemetry({
      type: 'telemetry',
      ch: s.ch,
      spi_ok: true,
      ver: '0x30',
      en: s.en,
      hw_en: s.hwEn,
      en_pin: 14,
      drv_enn_high: !s.hwEn,
      sd_mode: false,
      msteps: s.msteps,
      intpol: s.intpol,
      mode: s.mode,
      xactual: usteps,
      xtarget: targetUsteps,
      pos_deg: Number((s.posDeg * signDir).toFixed(2)),
      target_deg: Number((s.targetDeg * signDir).toFixed(2)),
      vel_rpm: Number((s.velRpm * signDir).toFixed(2)),
      tstep: moving ? Math.round(12000000 / ((absRpm / 60) * 51200)) : 1048575,
      x_enc: usteps,
      mscnt: ((usteps % 1024) + 1024) % 1024,
      cur_a: 0,
      cur_b: 0,
      stst: !moving,
      vzero: !moving,
      pos_ok: s.mode === 'pos' && Math.abs(s.targetDeg - s.posDeg) < 0.2,
      vel_ok: s.mode !== 'pos' && Math.abs(s.targetVelRpm - s.velRpm) < 0.5,
      stealth: stealthActive,
      fs: false,
      cs: s.en ? (moving ? 24 : 12) : 0,
      rms_ma: rmsMa,
      run_ma: s.runMa,
      hold_ma: s.holdMa,
      pwm_sum: s.en ? Math.min(255, Math.round(s.ofsAuto + absRpm * 0.7)) : 0,
      pwm_auto: 0,
      ofs_auto: s.ofsAuto,
      grad_auto: s.gradAuto,
      sg,
      fault: s.fault,
      flags: {
        reset: false,
        drv_err: false,
        uv_cp: false,
        ot: false,
        otpw: false,
        s2ga: false,
        s2gb: false,
        s2vsa: false,
        s2vsb: false,
        ola: false,
        olb: false,
        stall: s.stall,
        enc_dev: false,
      },
    });
  }

  _log(msg) {
    if (this.onLog) this.onLog(msg);
  }
}
