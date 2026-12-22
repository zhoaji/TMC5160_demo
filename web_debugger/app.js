import { Motor3DView } from './motor3d.js';
import { MotorTransport } from './serial.js';
import { IndustrialScope } from './scope.js';
import { solveMotionParameters, renderSimCurveCanvas } from './calculator.js';

const $ = (id) => document.getElementById(id);

// 1. Initialize Three.js 57 Stepper 3D Viewport & Industrial Oscilloscope
const motor3d = new Motor3DView($('threeCanvasWrap'));
const scope = new IndustrialScope($('scopeCanvas'), $('scopeTooltip'));

let alertTimer = null;
function showAlert(msg) {
  const el = $('alertBanner');
  if (!el) return;
  el.textContent = msg;
  el.style.display = 'block';
  if (alertTimer) clearTimeout(alertTimer);
  alertTimer = setTimeout(() => { el.style.display = 'none'; }, 4500);
}

// 3. SixPoint Ramp Preview Canvas
function drawRampPreview() {
  const canvas = $('rampPreview');
  const ctx = canvas.getContext('2d');
  const w = canvas.width;
  const h = canvas.height;
  ctx.clearRect(0, 0, w, h);

  const vmax = parseFloat($('rampVmax').value);
  const v1 = Math.min(vmax, parseFloat($('rampV1').value));
  const a1 = parseFloat($('rampA1').value);
  const amax = parseFloat($('rampAmax').value);
  const dmax = parseFloat($('rampDmax').value);
  const d1 = parseFloat($('rampD1').value);

  const t1 = v1 > 0 ? (v1 / 60) / Math.max(0.1, a1) : 0;
  const t2 = ((vmax - v1) / 60) / Math.max(0.1, amax);
  const tCruise = Math.max(0.15, (t1 + t2) * 0.65);
  const t3 = ((vmax - v1) / 60) / Math.max(0.1, dmax);
  const t4 = v1 > 0 ? (v1 / 60) / Math.max(0.1, d1) : 0;
  const totalT = Math.max(0.1, t1 + t2 + tCruise + t3 + t4);

  const padX = 12;
  const padY = 10;
  const px = (t) => padX + (t / totalT) * (w - padX * 2);
  const py = (v) => h - padY - (v / Math.max(10, vmax)) * (h - padY * 2);

  const pts = [
    [0, 0],
    [t1, v1],
    [t1 + t2, vmax],
    [t1 + t2 + tCruise, vmax],
    [t1 + t2 + tCruise + t3, v1],
    [totalT, 0],
  ];

  // Fill gradient
  const grad = ctx.createLinearGradient(0, padY, 0, h - padY);
  grad.addColorStop(0, 'rgba(56, 189, 248, 0.30)');
  grad.addColorStop(1, 'rgba(56, 189, 248, 0.02)');
  ctx.beginPath();
  pts.forEach(([t, v], i) => (i === 0 ? ctx.moveTo(px(t), py(v)) : ctx.lineTo(px(t), py(v))));
  ctx.closePath();
  ctx.fillStyle = grad;
  ctx.fill();

  // Curve stroke
  ctx.beginPath();
  pts.forEach(([t, v], i) => (i === 0 ? ctx.moveTo(px(t), py(v)) : ctx.lineTo(px(t), py(v))));
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 2;
  ctx.stroke();

  // V1 transition points
  ctx.fillStyle = '#fbbf24';
  for (const idx of [1, 4]) {
    ctx.beginPath();
    ctx.arc(px(pts[idx][0]), py(pts[idx][1]), 3, 0, Math.PI * 2);
    ctx.fill();
  }
}

// 4. Serial Log Helper
function appendLog(line) {
  const el = $('serialLog');
  const lines = el.textContent ? el.textContent.split('\n') : [];
  lines.push(line);
  if (lines.length > 140) lines.splice(0, lines.length - 140);
  el.textContent = lines.join('\n');
  el.scrollTop = el.scrollHeight;
}

// 5. Status Pill Helper
function setPill(id, text, cls) {
  const el = $(id);
  el.textContent = text;
  el.className = `pill ${cls}`;
}

// 6. Telemetry Update Handler
function onTelemetry(t) {
  motor3d.updateTelemetry(t);

  const posDeg = t.pos_deg ?? 0;
  const targetDeg = t.target_deg ?? 0;
  $('hudPosRev').textContent = (posDeg / 360).toFixed(2);
  $('hudTargetRev').textContent = (targetDeg / 360).toFixed(2);
  $('hudPosDeg').textContent = posDeg.toFixed(1);
  $('hudTargetDeg').textContent = targetDeg.toFixed(1);
  $('hudRpm').textContent = (t.vel_rpm ?? 0).toFixed(1);

  // Advance A <-> B cycle when position is reached
  onAbTelemetry(t);
  $('hudMode').textContent = t.mode || 'pos';
  const mstepTag = t.msteps ? ` · 1/${t.msteps}` : '';
  $('hudChopper').textContent = (t.stealth ? 'StealthChop2' : 'SpreadCycle') + mstepTag;
  $('hudCurrent').textContent = t.rms_ma ?? 0;
  $('hudCs').textContent = t.cs ?? 0;
  $('hudRunMa').textContent = t.run_ma ?? 0;
  $('hudSg').textContent = t.sg ?? 0;
  $('hudSgFill').style.width = `${Math.min(100, Math.round(((t.sg ?? 0) / 1023) * 100))}%`;

  $('valOfsAuto').textContent = t.ofs_auto ?? '--';
  $('valGradAuto').textContent = t.grad_auto ?? '--';
  $('valPwmSum').textContent = t.pwm_sum ?? '--';

  // Sync hardware/software enable switches with live telemetry
  if (typeof t.hw_en === 'boolean') {
    $('chkHwEnable').checked = t.hw_en;
  } else if (typeof t.drv_enn_high === 'boolean') {
    $('chkHwEnable').checked = !t.drv_enn_high;
  }
  if (typeof t.en === 'boolean') {
    $('chkEnable').checked = t.en;
  }

  // Status pills
  setPill('pillSpi', t.spi_ok ? `SPI OK (${t.ver})` : 'SPI 异常', t.spi_ok ? 'ok' : 'err');
  setPill('pillEn', t.en ? '功率级: 使能' : '功率级: 关闭', t.en ? 'ok' : '');
  setPill(
    'pillDrvEnn',
    t.drv_enn_high ? 'P4-6 EN: 高(硬件禁用)' : 'P4-6 EN: 低(允许驱动)',
    t.drv_enn_high ? 'warn' : 'ok'
  );
  setPill('pillStealth', t.stealth ? 'StealthChop2 静音' : 'SpreadCycle 强力', t.stealth ? 'ok' : 'info');

  const f = t.flags || {};
  if (f.ot) setPill('pillOt', '过温关断 OT!', 'err');
  else if (f.otpw) setPill('pillOt', '过温预警 OTPW', 'warn');
  else setPill('pillOt', '温度正常', 'ok');

  if (f.s2ga || f.s2gb || f.s2vsa || f.s2vsb) {
    setPill('pillShort', '桥臂短路保护!', 'err');
  } else if (f.uv_cp) {
    setPill('pillShort', '电荷泵欠压 UV_CP', 'err');
  } else if (f.ola || f.olb) {
    setPill('pillShort', '开路提示 OLA/B', 'warn');
  } else {
    setPill('pillShort', '桥臂正常', 'ok');
  }

  setPill('pillStall', f.stall ? '检测到堵转 STALL!' : '无堵转', f.stall ? 'err' : 'ok');

  const spiErr = t.spi_err ?? 0;
  const resets = t.resets ?? 0;
  setPill('pillLink', `误码:${spiErr} 复位:${resets}`, (spiErr > 0 || resets > 0) ? 'warn' : 'ok');

  scope.push({
    rpm: t.vel_rpm ?? 0,
    sg: t.sg ?? 0,
    ma: t.rms_ma ?? 0,
    posRev: posDeg / 360,
    posDeg,
    stealth: Boolean(t.stealth),
    fault: Boolean(t.fault),
  });
}

// Sync UI sliders/controls from real ESP32 hardware configuration
function onConfigSync(c) {
  const setRng = (id, valId, v) => {
    if (v === undefined || v === null) return;
    const el = $(id);
    if (el) el.value = v;
    const vel = $(valId);
    if (vel) vel.textContent = v;
  };
  setRng('rngRunMa', 'vRunMa', c.run_ma);
  setRng('rngHoldMa', 'vHoldMa', c.hold_ma);
  setRng('rngHoldDelay', 'vHoldDelay', c.iholddelay);
  setRng('rngStealthRpm', 'vStealthRpm', Math.round(c.stealth_rpm ?? 40));
  setRng('rngTpfd', 'vTpfd', c.tpfd);
  setRng('rngToff', 'vToff', c.toff);
  setRng('rngTbl', 'vTbl', c.tbl);
  setRng('rngHstrt', 'vHstrt', c.hstrt);
  setRng('rngHend', 'vHend', c.hend);
  setRng('rngFilt', 'vFilt', c.filt_isense);
  setRng('rngDrvStr', 'vDrvStr', c.drvstrength);
  setRng('rampVmax', 'vRampVmax', Math.round(c.vmax_rpm ?? 300));
  setRng('rampV1', 'vRampV1', Math.round(c.v1_rpm ?? 75));
  setRng('rampA1', 'vRampA1', Number(c.a1 ?? 1.2).toFixed(1));
  setRng('rampAmax', 'vRampAmax', Number(c.amax ?? 2.8).toFixed(1));
  setRng('rampDmax', 'vRampDmax', Number(c.dmax ?? 2.8).toFixed(1));
  setRng('rampD1', 'vRampD1', Number(c.d1 ?? 1.0).toFixed(1));
  setRng('rngSgt', 'vSgt', c.sgt);
  setRng('rngSgRpm', 'vSgRpm', Math.round(c.sg_rpm ?? 30));
  setRng('rngSemin', 'vSemin', c.semin);
  setRng('rngSemax', 'vSemax', c.semax);
  setRng('rngCoolRpm', 'vCoolRpm', Math.round(c.cool_rpm ?? 30));

  if (typeof c.stealth === 'boolean') $('chkStealth').checked = c.stealth;
  if (typeof c.dir === 'boolean') $('chkDirInvert').checked = c.dir;
  if (typeof c.intpol === 'boolean') $('chkIntpol').checked = c.intpol;
  if (typeof c.sg_stop === 'boolean') $('chkSgStop').checked = c.sg_stop;
  if (typeof c.sg_filt === 'boolean') $('chkSgFilt').checked = c.sg_filt;
  if (c.msteps) $('selMres').value = String(c.msteps);
  if (c.pwm_freq !== undefined) $('selPwmFreq').value = String(c.pwm_freq);
  if (c.freewheel !== undefined) $('selFreewheel').value = String(c.freewheel);
  if (c.size_mm) applyMotorSizeUi(c.size_mm, c.motor_id, false);
  drawRampPreview();
  appendLog('[SYNC] 已从 ESP32 同步全部硬件寄存器参数。');
}

// 7. Transport Instance
let activeChannel = 0;
const transport = new MotorTransport({
  onTelemetry,
  onConfig: onConfigSync,
  onAutoTune: (res) => {
    const box = $('atResultBox');
    if (box) {
      const clampNote = res.clamped ? ` · <b style="color:#fbbf24">已限流保护 ${res.run_ma}mA</b>` : '';
      const at1Note = res.at1 ? ' · AT#1已实测' : '';
      box.innerHTML =
        `<span>[${res.size_mm || selectedSizeMm}电机] HSTRT=<b>${res.hstrt}</b> HEND=<b>${res.hend}</b> TOFF=<b>${res.toff}</b> TBL=<b>${res.tbl}</b>${clampNote}</span>` +
        `<span>OFS=<b>${res.ofs_auto ?? res.pwm_ofs}</b> GRAD=<b>${res.grad_auto ?? res.pwm_grad}</b> 静音上限<b>${res.max_pwm_rpm}RPM</b>${at1Note}</span>`;
    }
    if (res.run_ma) {
      $('rngRunMa').value = res.run_ma;
      $('vRunMa').textContent = res.run_ma;
    }
    if (res.hold_ma !== undefined) {
      $('rngHoldMa').value = res.hold_ma;
      $('vHoldMa').textContent = res.hold_ma;
    }
    syncAutoTuneToCalculator(res);
    showAlert(
      res.clamped
        ? `AutoTune 完成：检测到电流超出电机额定值，已自动保护限流至 ${res.run_ma} mA！`
        : `AutoTune 整定完成 (${res.size_mm || selectedSizeMm} 步进电机)！理论静音上限 ${res.max_pwm_rpm} RPM。`
    );
    setTimeout(() => send('config'), 150);
  },
  onAt2: (res) => {
    showAlert(`动态实测校准完成：PWM_OFS_AUTO=${res.pwm_ofs_auto}, PWM_GRAD_AUTO=${res.pwm_grad_auto}`);
    setTimeout(() => send('config'), 150);
  },
  onWarn: showAlert,
  onLog: appendLog,
  onConnectionChange: (mode) => {
    const dot = $('connDot');
    const btnConn = $('btnConnect');
    const btnSim = $('btnSimToggle');

    dot.className = 'brand-dot';
    btnSim.classList.remove('active-sim');
    if (mode === 'serial') {
      dot.classList.add('connected');
      btnConn.textContent = '断开串口';
      btnSim.textContent = '模拟演示';
    } else if (mode === 'sim') {
      dot.classList.add('sim');
      btnConn.textContent = '连接串口 (WebSerial)';
      btnSim.textContent = '退出模拟';
      btnSim.classList.add('active-sim');
    } else {
      btnConn.textContent = '连接串口 (WebSerial)';
      btnSim.textContent = '模拟演示';
    }
  },
});

const send = (cmd) => transport.sendCommand(`ch ${activeChannel} ${cmd}`);

// 8. Bind UI Events
// Topbar
$('btnConnect').addEventListener('click', () => {
  if (transport.connected) transport.disconnectSerial();
  else transport.connectSerial();
});

$('btnSimToggle').addEventListener('click', () => {
  if (transport.simActive) transport.stopSimulation();
  else transport.startSimulation();
});

$('btnEstop').addEventListener('click', () => {
  stopAbCycle();
  $('chkHwEnable').checked = false;
  $('chkEnable').checked = false;
  send('estop');
});

$('modelFileInput').addEventListener('change', async (e) => {
  const file = e.target.files?.[0];
  if (!file) return;
  try {
    await motor3d.loadCustomModel(file);
    appendLog(`[3D] 已加载自定义模型: ${file.name}`);
  } catch (err) {
    appendLog(`[3D] 模型加载失败: ${err.message}`);
  }
});

// Channels
document.querySelectorAll('.ch-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.ch-btn').forEach((b) => b.classList.remove('active'));
    btn.classList.add('active');
    activeChannel = parseInt(btn.dataset.ch, 10);
    transport.sendCommand(`select ${activeChannel}`);
  });
});

// Camera presets
document.querySelectorAll('.cam-btn').forEach((btn) => {
  btn.addEventListener('click', () => motor3d.setCameraPreset(btn.dataset.cam));
});

// Tabs
document.querySelectorAll('.tab-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.tab-btn').forEach((b) => b.classList.remove('active'));
    document.querySelectorAll('.tab-panel').forEach((p) => p.classList.remove('active'));
    btn.classList.add('active');
    $(`tab-${btn.dataset.tab}`).classList.add('active');
    if (btn.dataset.tab === 'calc') {
      runCalculatorUpdate();
    }
  });
});

// Motion Controls
$('chkHwEnable').addEventListener('change', (e) => send(`hw_en ${e.target.checked ? 1 : 0}`));
$('chkEnable').addEventListener('change', (e) => send(`enable ${e.target.checked ? 1 : 0}`));
$('chkDirInvert').addEventListener('change', (e) => send(`dir ${e.target.checked ? 1 : 0}`));
$('btnZero').addEventListener('click', () => send('zero'));
$('btnSoftStop').addEventListener('click', () => {
  stopAbCycle();
  send('stop');
});
$('btnClearFaults').addEventListener('click', () => send('clear'));
$('btnSyncCfg').addEventListener('click', () => send('config'));

// Oscilloscope toolbar controls
$('chkChRpm').addEventListener('change', (e) => scope.setChannel('rpm', e.target.checked));
$('chkChSg').addEventListener('change', (e) => scope.setChannel('sg', e.target.checked));
$('chkChMa').addEventListener('change', (e) => scope.setChannel('ma', e.target.checked));
$('chkChPos').addEventListener('change', (e) => scope.setChannel('pos', e.target.checked));
$('selScopeWin').addEventListener('change', (e) => scope.setWindowSec(parseInt(e.target.value, 10) || 20));
$('btnScopePause').addEventListener('click', () => {
  const next = !scope.paused;
  scope.setPaused(next);
  $('btnScopePause').textContent = next ? '继续' : '暂停';
});
$('btnScopeClear').addEventListener('click', () => scope.clear());
$('btnScopeCsv').addEventListener('click', () => scope.exportCsv());

document.querySelectorAll('.preset-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('.preset-btn').forEach((b) => b.classList.remove('active'));
    btn.classList.add('active');
    send(`preset ${btn.dataset.preset}`);
    setTimeout(() => send('config'), 150);
  });
});

// Position & Stroke Control (arbitrary revolutions / degrees / mm)
function valueToDegrees(val) {
  const unit = $('selPosUnit').value;
  if (unit === 'rev') return val * 360;
  if (unit === 'mm') {
    const mmPerRev = Math.max(0.01, parseFloat($('inpMmPerRev').value) || 10);
    return (val / mmPerRev) * 360;
  }
  return val;
}

function updateMoveSummary() {
  const val = parseFloat($('inpPosVal').value) || 0;
  const deg = valueToDegrees(val);
  const rev = deg / 360;
  $('valMoveSummary').textContent = `${rev.toFixed(2)} 圈 · ${deg.toFixed(0)}°`;
  $('leadBox').style.display = $('selPosUnit').value === 'mm' ? 'flex' : 'none';
}

$('inpPosVal').addEventListener('input', updateMoveSummary);
$('selPosUnit').addEventListener('change', updateMoveSummary);
$('inpMmPerRev').addEventListener('input', updateMoveSummary);

$('btnMoveAbs').addEventListener('click', () => {
  stopAbCycle();
  const deg = valueToDegrees(parseFloat($('inpPosVal').value) || 0);
  send(`deg ${deg.toFixed(2)}`);
});
$('btnMoveRel').addEventListener('click', () => {
  stopAbCycle();
  const deg = valueToDegrees(parseFloat($('inpPosVal').value) || 0);
  send(`degrel ${deg.toFixed(2)}`);
});
document.querySelectorAll('.jog-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    stopAbCycle();
    send(`degrel ${btn.dataset.deg}`);
  });
});

// A <-> B Reciprocating Stroke Cycle
const abState = {
  running: false,
  leg: 'B',       // Next target: 'B' or 'A'
  waitingDwell: false,
  dwellTimer: null,
};

function stopAbCycle() {
  if (abState.dwellTimer) {
    clearTimeout(abState.dwellTimer);
    abState.dwellTimer = null;
  }
  abState.running = false;
  abState.waitingDwell = false;
  const btn = $('btnAbToggle');
  if (btn) {
    btn.textContent = '开始往复';
    btn.className = 'btn btn-mini btn-primary';
  }
}

function commandAbLeg(leg) {
  abState.leg = leg;
  abState.waitingDwell = false;
  const val = parseFloat($(leg === 'B' ? 'inpAbB' : 'inpAbA').value) || 0;
  const deg = valueToDegrees(val);
  send(`deg ${deg.toFixed(2)}`);
}

function onAbTelemetry(t) {
  if (!abState.running || abState.waitingDwell) return;
  if (t.fault || !t.en) {
    stopAbCycle();
    return;
  }
  const targetVal = parseFloat($(abState.leg === 'B' ? 'inpAbB' : 'inpAbA').value) || 0;
  const targetDeg = valueToDegrees(targetVal);
  const arrived = t.pos_ok && Math.abs((t.pos_deg ?? 0) - targetDeg) < 2.0 && Math.abs(t.vel_rpm ?? 0) < 0.5;
  if (arrived) {
    abState.waitingDwell = true;
    const dwellMs = Math.max(100, parseInt($('inpAbDwell').value, 10) || 1000);
    const nextLeg = abState.leg === 'B' ? 'A' : 'B';
    abState.dwellTimer = setTimeout(() => {
      if (abState.running) commandAbLeg(nextLeg);
    }, dwellMs);
  }
}

$('btnAbToggle').addEventListener('click', () => {
  if (abState.running) {
    stopAbCycle();
    send('stop');
  } else {
    abState.running = true;
    $('btnAbToggle').textContent = '停止往复';
    $('btnAbToggle').className = 'btn btn-mini btn-danger';
    commandAbLeg('B');
  }
});

updateMoveSummary();

$('rngVelRpm').addEventListener('input', (e) => {
  $('valVelRpm').textContent = e.target.value;
  $('inpVelRpm').value = e.target.value;
});
$('rngVelRpm').addEventListener('change', (e) => {
  stopAbCycle();
  send(`vel ${e.target.value}`);
});
$('inpVelRpm').addEventListener('input', (e) => {
  const v = Math.max(-1000, Math.min(1000, parseFloat(e.target.value) || 0));
  $('rngVelRpm').value = v;
  $('valVelRpm').textContent = v;
});
$('btnApplyVel').addEventListener('click', () => {
  stopAbCycle();
  const v = Math.max(-1000, Math.min(1000, parseFloat($('inpVelRpm').value) || 0));
  $('rngVelRpm').value = v;
  $('valVelRpm').textContent = v;
  send(`vel ${v}`);
});
document.querySelectorAll('.vel-quick').forEach((btn) => {
  btn.addEventListener('click', () => {
    stopAbCycle();
    $('rngVelRpm').value = btn.dataset.rpm;
    $('inpVelRpm').value = btn.dataset.rpm;
    $('valVelRpm').textContent = btn.dataset.rpm;
    send(`vel ${btn.dataset.rpm}`);
  });
});

// SixPoint Ramp Sliders
const rampIds = [
  ['rampVmax', 'vRampVmax'],
  ['rampV1', 'vRampV1'],
  ['rampA1', 'vRampA1'],
  ['rampAmax', 'vRampAmax'],
  ['rampDmax', 'vRampDmax'],
  ['rampD1', 'vRampD1'],
];
rampIds.forEach(([rngId, valId]) => {
  $(rngId).addEventListener('input', (e) => {
    $(valId).textContent = e.target.value;
    drawRampPreview();
  });
});
$('btnApplyRamp').addEventListener('click', () => {
  send(
    `ramp ${$('rampVmax').value} ${$('rampA1').value} ${$('rampV1').value} ` +
    `${$('rampAmax').value} ${$('rampDmax').value} ${$('rampD1').value}`
  );
});

// Tuning Sliders
const simpleBinds = [
  ['rngRunMa', 'vRunMa'],
  ['rngHoldMa', 'vHoldMa'],
  ['rngHoldDelay', 'vHoldDelay'],
  ['rngStealthRpm', 'vStealthRpm'],
  ['rngTpfd', 'vTpfd'],
  ['rngToff', 'vToff'],
  ['rngTbl', 'vTbl'],
  ['rngHstrt', 'vHstrt'],
  ['rngHend', 'vHend'],
  ['rngFilt', 'vFilt'],
  ['rngDrvStr', 'vDrvStr'],
  ['rngSgt', 'vSgt'],
  ['rngSgRpm', 'vSgRpm'],
  ['rngSemin', 'vSemin'],
  ['rngSemax', 'vSemax'],
  ['rngCoolRpm', 'vCoolRpm'],
];
simpleBinds.forEach(([rngId, valId]) => {
  $(rngId).addEventListener('input', (e) => {
    $(valId).textContent = e.target.value;
  });
});

// Multi-Size Motor Catalog & Physics-based AutoTune (28 / 35 / 42 / 57 / 86 mm)
const FRAME_META = {
  28: { title: 'MOTODRIVE 28', tag: 'NEMA 11 (28×28mm)', defaultId: '28x45' },
  35: { title: 'MOTODRIVE 35', tag: 'NEMA 14 (35×35mm)', defaultId: '35x36' },
  42: { title: 'MOTODRIVE 42', tag: 'NEMA 17 (42×42mm)', defaultId: '42x48' },
  57: { title: 'MOTODRIVE 57', tag: 'NEMA 23 (57×57mm)', defaultId: '57x76' },
  86: { title: 'MOTODRIVE 86', tag: 'NEMA 34 (86×86mm)', defaultId: '86x80' },
};

const MOTOR_CATALOG = [
  // 28 Stepper Motors (NEMA 11)
  { id: '28x32',  size: 28, label: '28×32mm 标准短机身 (0.67A / 5.6Ω / 3.4mH / 0.06N·m)', r: 5.6, l: 3.4, t: 0.06,  i: 0.67, runMa: 480,  holdMa: 180 },
  { id: '28x45',  size: 28, label: '28×45mm 大转矩低阻 (0.95A / 3.2Ω / 2.5mH / 0.10N·m)', r: 3.2, l: 2.5, t: 0.10,  i: 0.95, runMa: 680,  holdMa: 250 },
  { id: '28x45h', size: 28, label: '28×45mm 标准高阻款 (0.67A / 6.8Ω / 4.9mH / 0.095N·m)', r: 6.8, l: 4.9, t: 0.095, i: 0.67, runMa: 500,  holdMa: 200 },
  { id: '28x51',  size: 28, label: '28×51mm 加长高转矩 (1.0A / 3.8Ω / 3.2mH / 0.12N·m)',  r: 3.8, l: 3.2, t: 0.12,  i: 1.00, runMa: 725,  holdMa: 250 },
  // 35 Stepper Motors (NEMA 14)
  { id: '35x36',  size: 35, label: '35×36mm 标准款 (1.0A / 2.7Ω / 4.3mH / 0.18N·m)',     r: 2.7, l: 4.3, t: 0.18,  i: 1.00, runMa: 725,  holdMa: 275 },
  { id: '35x52',  size: 35, label: '35×52mm 加长款 (1.5A / 2.0Ω / 3.2mH / 0.40N·m)',     r: 2.0, l: 3.2, t: 0.40,  i: 1.50, runMa: 1100, holdMa: 400 },
  // 42 Stepper Motors (NEMA 17)
  { id: '42x40',  size: 42, label: '42×40mm 标准款 (1.5A / 2.1Ω / 4.0mH / 0.42N·m)',     r: 2.1, l: 4.0, t: 0.42,  i: 1.50, runMa: 1050, holdMa: 400 },
  { id: '42x48',  size: 42, label: '42×48mm 主流高扭款 (1.7A / 1.6Ω / 3.2mH / 0.55N·m)', r: 1.6, l: 3.2, t: 0.55,  i: 1.70, runMa: 1250, holdMa: 450 },
  { id: '42x60',  size: 42, label: '42×60mm 加长高速款 (2.0A / 1.4Ω / 3.0mH / 0.75N·m)', r: 1.4, l: 3.0, t: 0.75,  i: 2.00, runMa: 1450, holdMa: 500 },
  // 57 Stepper Motors (NEMA 23)
  { id: '57x56',  size: 57, label: '57×56mm 短机身 (2.8A / 0.9Ω / 2.5mH / 1.2N·m)',      r: 0.9, l: 2.5, t: 1.20,  i: 2.80, runMa: 1850, holdMa: 600 },
  { id: '57x76',  size: 57, label: '57×76mm 标准款 (3.0A / 1.0Ω / 3.2mH / 1.8N·m)',      r: 1.0, l: 3.2, t: 1.80,  i: 3.00, runMa: 2000, holdMa: 650 },
  { id: '57x82',  size: 57, label: '57×82mm 大电流款 (4.0A / 0.7Ω / 2.2mH / 2.2N·m)',    r: 0.7, l: 2.2, t: 2.20,  i: 4.00, runMa: 2400, holdMa: 750 },
  { id: '57x112', size: 57, label: '57×112mm 重载加长款 (4.2A / 0.9Ω / 3.8mH / 3.0N·m)', r: 0.9, l: 3.8, t: 3.00,  i: 4.20, runMa: 2600, holdMa: 800 },
  // 86 Stepper Motors (NEMA 34)
  { id: '86x80',  size: 86, label: '86×80mm 标准工业款 (5.6A / 0.45Ω / 3.5mH / 4.5N·m)', r: 0.45, l: 3.5, t: 4.50, i: 5.60, runMa: 3500, holdMa: 1000 },
];

let selectedSizeMm = 57;

function updateSafetyTag() {
  const ratedMa = Math.round((parseFloat($('atRatedA').value) || 1.0) * 1000);
  $('atSafetyTag').textContent = `${selectedSizeMm}电机 · 额定 ${ratedMa}mA`;
}

function selectPresetModel(id, prefillCurrent = true) {
  const m = MOTOR_CATALOG.find((item) => item.id === id);
  if (!m) {
    updateSafetyTag();
    return;
  }
  $('atR').value = m.r;
  $('atL').value = m.l;
  $('atTorque').value = m.t;
  $('atRatedA').value = m.i;
  if (prefillCurrent) {
    $('rngRunMa').value = m.runMa;
    $('vRunMa').textContent = m.runMa;
    $('rngHoldMa').value = m.holdMa;
    $('vHoldMa').textContent = m.holdMa;
  }
  updateSafetyTag();
}

function applyMotorSizeUi(sizeMm, preferredId = null, prefillCurrent = true) {
  const size = FRAME_META[sizeMm] ? Number(sizeMm) : 57;
  selectedSizeMm = size;
  const meta = FRAME_META[size];

  document.querySelectorAll('.size-btn').forEach((btn) => {
    btn.classList.toggle('active', Number(btn.dataset.size) === size);
  });
  $('brandTitleText').textContent = meta.title;
  $('brandMotorTag').textContent = meta.tag;
  motor3d.setMotorSize(size);

  // Rebuild filtered dropdown for this motor size
  const sel = $('selMotorDb');
  const models = MOTOR_CATALOG.filter((m) => m.size === size);
  sel.innerHTML = '';
  for (const m of models) {
    const opt = document.createElement('option');
    opt.value = m.id;
    opt.textContent = m.label;
    sel.appendChild(opt);
  }
  const customOpt = document.createElement('option');
  customOpt.value = 'custom';
  customOpt.textContent = `自定义 ${size} 步进电机参数`;
  sel.appendChild(customOpt);

  const targetId = (preferredId && (preferredId === 'custom' || models.some((m) => m.id === preferredId)))
    ? preferredId
    : meta.defaultId;
  sel.value = targetId;
  if (targetId !== 'custom') {
    selectPresetModel(targetId, prefillCurrent);
  } else {
    updateSafetyTag();
  }
}

document.querySelectorAll('.size-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    applyMotorSizeUi(Number(btn.dataset.size), null, true);
  });
});

$('selMotorDb').addEventListener('change', (e) => {
  selectPresetModel(e.target.value, true);
});

$('atRatedA').addEventListener('input', updateSafetyTag);

$('btnAutoTune').addEventListener('click', () => {
  const r = parseFloat($('atR').value) || 1.0;
  const l = parseFloat($('atL').value) || 3.2;
  const t = parseFloat($('atTorque').value) || 0.1;
  const iRated = parseFloat($('atRatedA').value) || 1.0;
  let iRun = (parseFloat($('rngRunMa').value) || 500) / 1000;
  if (iRun > iRated * 1.05) {
    iRun = Number((iRated * 0.80).toFixed(2));
    $('rngRunMa').value = Math.round(iRun * 1000);
    $('vRunMa').textContent = Math.round(iRun * 1000);
  }
  const iHold = Math.min(iRun, (parseFloat($('rngHoldMa').value) || 200) / 1000);
  const v = parseFloat($('atVolts').value) || 24;
  const goal = $('atGoal').value;
  const presetId = $('selMotorDb').value || 'custom';
  const syncRamp = $('chkAtSyncRamp').checked ? 1 : 0;
  send(
    `autotune ${r} ${l} ${t} ${iRated} ${iRun.toFixed(2)} ${iHold.toFixed(2)} ` +
    `${v} ${goal} ${selectedSizeMm} ${presetId} ${syncRamp}`
  );
});

$('btnAtFull').addEventListener('click', () => {
  send('at2');
});

// ============================================================================
// Engineering Motion & Parameter Calculator
// ============================================================================
let latestCalcResult = null;

function syncAutoTuneToCalculator(res = null) {
  if (res) {
    if (res.ofs_auto || res.pwm_ofs) $('calcOfs').value = res.ofs_auto ?? res.pwm_ofs;
    if (res.grad_auto || res.pwm_grad) $('calcGrad').value = res.grad_auto ?? res.pwm_grad;
    if (res.max_pwm_rpm) $('calcMaxPwmRpm').value = Math.round(res.max_pwm_rpm);
    if (res.hstrt !== undefined) $('calcHstrt').value = res.hstrt;
    if (res.hend !== undefined) $('calcHend').value = res.hend;
  } else {
    const liveOfs = parseInt($('valOfsAuto').textContent, 10);
    const liveGrad = parseInt($('valGradAuto').textContent, 10);
    if (!Number.isNaN(liveOfs) && liveOfs > 0) $('calcOfs').value = liveOfs;
    if (!Number.isNaN(liveGrad) && liveGrad > 0) $('calcGrad').value = liveGrad;
    $('calcHstrt').value = $('rngHstrt').value;
    $('calcHend').value = $('rngHend').value;
    // Recompute theoretical max_pwm_rpm from OFS & GRAD
    const ofs = Math.max(1, Math.min(254, parseInt($('calcOfs').value, 10) || 34));
    const grad = Math.max(1, parseInt($('calcGrad').value, 10) || 5);
    $('calcMaxPwmRpm').value = Math.round(((12e6 * (255 - ofs)) / (grad * 65536 * 200)) * 60);
  }
  $('calcRatedA').value = $('atRatedA').value;
  $('calcVolts').value = $('atVolts').value;
  runCalculatorUpdate();
}

function runCalculatorUpdate() {
  const inp = {
    sizeMm: selectedSizeMm,
    ofs: parseFloat($('calcOfs').value),
    grad: parseFloat($('calcGrad').value),
    maxPwmRpm: parseFloat($('calcMaxPwmRpm').value),
    hstrt: parseInt($('calcHstrt').value, 10),
    hend: parseInt($('calcHend').value, 10),
    toff: parseInt($('rngToff').value, 10) || 3,
    tbl: parseInt($('rngTbl').value, 10) || (selectedSizeMm <= 35 ? 1 : 2),
    ratedA: parseFloat($('calcRatedA').value),
    volts: parseFloat($('calcVolts').value),
    rOhm: parseFloat($('atR').value),
    lMh: parseFloat($('atL').value),
    torqueNm: parseFloat($('atTorque').value),
    targetRevs: parseFloat($('calcRevs').value),
    targetRpm: parseFloat($('calcRpm').value),
    driveMode: $('calcMode').value,
    loadLevel: $('calcLoad').value,
    smoothStyle: $('calcStyle').value,
  };

  const res = solveMotionParameters(inp);
  latestCalcResult = res;

  // Status badge & total time
  const pill = $('calcStatusPill');
  if (res.severity === 'err') {
    pill.textContent = '参数超限 / 不可行';
    pill.className = 'pill err';
  } else if (res.severity === 'warn') {
    pill.textContent = '可运行 · 建议优化';
    pill.className = 'pill warn';
  } else {
    pill.textContent = '最优可行';
    pill.className = 'pill ok';
  }
  $('calcTimeBadge').textContent = res.sim ? `预计 ${res.sim.totalTimeSec.toFixed(2)} 秒` : '预计 -- 秒';

  // Diagnostic messages & actionable tips
  const diag = $('calcDiagBox');
  diag.className = `calc-diag-box ${res.severity}`;
  const issueHtml = res.issues.map((it) => `<div>• ${it.text}</div>`).join('');
  const tipsHtml = res.tips.length
    ? `<div class="calc-tips"><b>调整指引：</b><br>${res.tips.map((t) => `<div>${t}</div>`).join('')}</div>`
    : '';
  diag.innerHTML = issueHtml + tipsHtml;

  // Render simulated curve
  renderSimCurveCanvas($('calcSimCanvas'), res);

  // Render recommended parameter table
  const tbl = $('calcRecTable');
  if (!res.rec || !res.sim) {
    tbl.innerHTML = '<div class="calc-rec-item" style="grid-column:1/-1">等待输入有效参数...</div>';
    return;
  }
  const r = res.rec;
  const s = res.sim;
  const freqLabel = r.pwmFreq === 1 ? '35.1kHz' : '23.4kHz';
  const modeLabel = !r.stealthEnabled ? '纯SpreadCycle' : (r.switchRpm === 0 ? '全速StealthChop2' : `切换@${r.switchRpm}RPM`);
  tbl.innerHTML =
    `<div class="calc-rec-item"><span>运行/保持电流</span><b>${r.runMa}/${r.holdMa}mA</b></div>` +
    `<div class="calc-rec-item"><span>斩波模式</span><b>${modeLabel}</b></div>` +
    `<div class="calc-rec-item"><span>VMAX / V1</span><b>${r.vmaxRpm} / ${r.v1Rpm} RPM</b></div>` +
    `<div class="calc-rec-item"><span>A1 / AMAX</span><b>${r.a1} / ${r.amax} rps²</b></div>` +
    `<div class="calc-rec-item"><span>DMAX / D1</span><b>${r.dmax} / ${r.d1} rps²</b></div>` +
    `<div class="calc-rec-item"><span>PWM频率 / TPFD</span><b>${freqLabel} / ${r.tpfd}</b></div>` +
    `<div class="calc-rec-item"><span>TOFF/TBL/HSTRT/HEND</span><b>${r.toff}/${r.tbl}/${r.hstrt}/${r.hend}</b></div>` +
    `<div class="calc-rec-item"><span>细分 / 降流延时</span><b>${r.msteps} / ${r.iholdDelay}</b></div>` +
    `<div class="calc-rec-item"><span>加/匀/减速圈数</span><b>${s.accelRevs.toFixed(1)}/${s.cruiseRevs.toFixed(1)}/${s.decelRevs.toFixed(1)}</b></div>` +
    `<div class="calc-rec-item"><span>PWM占空比/转矩余量</span><b>${r.pwmDutyPct}% / ${r.torquePct}%</b></div>`;
}

function applyCalculatedToUi(rec) {
  if (!rec) return;
  const setSlider = (id, valId, v) => {
    $(id).value = v;
    if (valId) $(valId).textContent = v;
  };

  // Position stroke
  $('selPosUnit').value = 'rev';
  $('inpPosVal').value = rec.targetRevs;
  updateMoveSummary();

  // SixPoint Ramp
  setSlider('rampVmax', 'vRampVmax', rec.vmaxRpm);
  setSlider('rampV1', 'vRampV1', rec.v1Rpm);
  setSlider('rampA1', 'vRampA1', rec.a1);
  setSlider('rampAmax', 'vRampAmax', rec.amax);
  setSlider('rampDmax', 'vRampDmax', rec.dmax);
  setSlider('rampD1', 'vRampD1', rec.d1);
  drawRampPreview();

  // Current, StealthChop2, Microsteps & Chopper
  setSlider('rngRunMa', 'vRunMa', rec.runMa);
  setSlider('rngHoldMa', 'vHoldMa', rec.holdMa);
  setSlider('rngHoldDelay', 'vHoldDelay', rec.iholdDelay);
  $('chkStealth').checked = rec.stealthEnabled;
  setSlider('rngStealthRpm', 'vStealthRpm', rec.switchRpm);
  $('selPwmFreq').value = String(rec.pwmFreq);
  $('selMres').value = String(rec.msteps);
  $('chkIntpol').checked = rec.intpol;
  setSlider('rngTpfd', 'vTpfd', rec.tpfd);
  setSlider('rngToff', 'vToff', rec.toff);
  setSlider('rngTbl', 'vTbl', rec.tbl);
  setSlider('rngHstrt', 'vHstrt', rec.hstrt);
  setSlider('rngHend', 'vHend', rec.hend);
  setSlider('rngFilt', 'vFilt', rec.filtIsense);
  setSlider('rngDrvStr', 'vDrvStr', rec.drvStrength);
}

['calcOfs', 'calcGrad'].forEach((id) => {
  $(id).addEventListener('input', () => {
    const ofs = Math.max(1, Math.min(254, parseInt($('calcOfs').value, 10) || 34));
    const grad = Math.max(1, parseInt($('calcGrad').value, 10) || 5);
    $('calcMaxPwmRpm').value = Math.round(((12e6 * (255 - ofs)) / (grad * 65536 * 200)) * 60);
    runCalculatorUpdate();
  });
});

['calcMaxPwmRpm', 'calcHstrt', 'calcHend', 'calcRatedA', 'calcVolts',
 'calcRevs', 'calcRpm', 'calcMode', 'calcLoad', 'calcStyle'].forEach((id) => {
  $(id).addEventListener('input', runCalculatorUpdate);
  $(id).addEventListener('change', runCalculatorUpdate);
});

$('btnCalcPullAt').addEventListener('click', () => {
  syncAutoTuneToCalculator(null);
  showAlert('已读取当前电机规格与自整定寄存器参数。');
});

$('btnCalcFillUi').addEventListener('click', () => {
  if (!latestCalcResult || !latestCalcResult.rec) return;
  applyCalculatedToUi(latestCalcResult.rec);
  showAlert('已将推荐最优参数自动填入「运动控制」与「静音整定」面板！');
});

$('btnCalcApplyHw').addEventListener('click', async () => {
  if (!latestCalcResult || !latestCalcResult.rec) return;
  if (!latestCalcResult.feasible) {
    showAlert('当前组合存在不可行项（红色提示），请先按调整指引修正后再下发芯片！');
    return;
  }
  const r = latestCalcResult.rec;
  applyCalculatedToUi(r);
  await send(`current ${r.runMa} ${r.holdMa} ${r.iholdDelay}`);
  await send(`mres ${r.msteps} ${r.intpol ? 1 : 0}`);
  await send(`chopper ${r.toff} ${r.tbl} ${r.hstrt} ${r.hend} ${r.tpfd} ${r.filtIsense} ${r.drvStrength}`);
  await send(`stealth ${r.stealthEnabled ? 1 : 0} ${r.switchRpm} ${r.pwmFreq} 0`);
  await send(`ramp ${r.vmaxRpm} ${r.a1} ${r.v1Rpm} ${r.amax} ${r.dmax} ${r.d1}`);
  showAlert(`全部最优参数已下发芯片！切到「运动控制」点定位即可按 ${r.vmaxRpm} RPM 运行 ${r.targetRevs} 圈。`);
});

applyMotorSizeUi(57, '57x76', false);
runCalculatorUpdate();

$('btnApplyCurrent').addEventListener('click', () => {
  send(`current ${$('rngRunMa').value} ${$('rngHoldMa').value} ${$('rngHoldDelay').value}`);
});

$('btnApplyStealth').addEventListener('click', () => {
  const en = $('chkStealth').checked ? 1 : 0;
  send(`stealth ${en} ${$('rngStealthRpm').value} ${$('selPwmFreq').value} ${$('selFreewheel').value}`);
});

$('btnAt1').addEventListener('click', () => send('at1'));

$('btnApplyMres').addEventListener('click', () => {
  const ms = $('selMres').value;
  const intpol = $('chkIntpol').checked ? 1 : 0;
  send(`mres ${ms} ${intpol}`);
});

// Live TPFD resonance dampening tuning on slider release
$('rngTpfd').addEventListener('change', (e) => send(`tpfd ${e.target.value}`));

$('btnApplyChopper').addEventListener('click', () => {
  send(
    `chopper ${$('rngToff').value} ${$('rngTbl').value} ${$('rngHstrt').value} ` +
    `${$('rngHend').value} ${$('rngTpfd').value} ${$('rngFilt').value} ${$('rngDrvStr').value}`
  );
});

// StallGuard2 & CoolStep
$('btnApplySg').addEventListener('click', () => {
  const stop = $('chkSgStop').checked ? 1 : 0;
  const filt = $('chkSgFilt').checked ? 1 : 0;
  send(`sg ${stop} ${$('rngSgt').value} ${$('rngSgRpm').value} ${filt}`);
});

$('btnApplyCool').addEventListener('click', () => {
  send(`coolstep ${$('rngSemin').value} ${$('rngSemax').value} ${$('rngCoolRpm').value} 0`);
});

// Raw Register Access
$('btnRegRead').addEventListener('click', () => send(`reg r ${$('inpRegAddr').value.trim()}`));
$('btnRegWrite').addEventListener('click', () => {
  send(`reg w ${$('inpRegAddr').value.trim()} ${$('inpRegVal').value.trim()}`);
});

// Terminal
$('btnClearLog').addEventListener('click', () => { $('serialLog').textContent = ''; });
const submitCmd = () => {
  const val = $('inpCmd').value.trim();
  if (!val) return;
  transport.sendCommand(val);
  $('inpCmd').value = '';
};
$('btnSendCmd').addEventListener('click', submitCmd);
$('inpCmd').addEventListener('keydown', (e) => { if (e.key === 'Enter') submitCmd(); });

// Initial draw + start in Demo Simulation Mode so 3D motor is alive right away
drawRampPreview();
scope.resize();
$('chkHwEnable').checked = true;
$('chkEnable').checked = true;
transport.startSimulation();
