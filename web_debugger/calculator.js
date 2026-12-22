/**
 * Engineering Motion & TMC5160 Parameter Calculator + SixPoint Trajectory Simulator.
 *
 * Solves optimal current, StealthChop2/SpreadCycle configuration, chopper registers,
 * and SixPoint acceleration/deceleration profile from:
 *   1. AutoTune results (OFS, GRAD, max_pwm_rpm, HSTRT/HEND/TOFF/TBL + motor R/L/T/I/V)
 *   2. Target revolutions (stroke)
 *   3. Target max RPM
 *   4. Acoustic/Torque mode (Full Silent vs Full High-Torque vs Hybrid Auto-Switch)
 *   + Optional load ratio & smoothness style
 */

export function solveMotionParameters(inp) {
  const issues = [];    // { level: 'err' | 'warn' | 'ok', text: string }
  const tips = [];      // Actionable adjustment hints for the engineer

  const sizeMm = Number(inp.sizeMm) || 28;
  const ofs = Math.max(1, Math.min(255, Math.round(Number(inp.ofs) || 34)));
  const grad = Math.max(1, Math.min(255, Math.round(Number(inp.grad) || 5)));
  const volts = Math.max(8, Math.min(60, Number(inp.volts) || 24));
  const ratedA = Math.max(0.1, Number(inp.ratedA) || 0.95);
  const rOhm = Math.max(0.05, Number(inp.rOhm) || 3.2);
  const lMh = Math.max(0.05, Number(inp.lMh) || 2.5);
  const torqueNm = Math.max(0.005, Number(inp.torqueNm) || 0.1);

  // Derive or accept max_pwm_rpm
  const calcMaxPwmRpm = Math.round(((12e6 * Math.max(1, 255 - ofs)) / (grad * 65536 * 200)) * 60);
  const maxPwmRpm = Math.max(10, Number(inp.maxPwmRpm) || calcMaxPwmRpm);

  const targetRevs = Number(inp.targetRevs);
  const targetRpm = Number(inp.targetRpm);
  const driveMode = inp.driveMode || 'silent';     // 'silent' | 'torque' | 'hybrid'
  const loadLevel = inp.loadLevel || 'medium';     // 'light' | 'medium' | 'heavy'
  const smoothStyle = inp.smoothStyle || 'balanced'; // 'liquid' | 'balanced' | 'fast'

  if (!(targetRevs > 0) || !(targetRpm > 0)) {
    return {
      feasible: false,
      severity: 'err',
      issues: [{ level: 'err', text: '请输入大于 0 的目标运行圈数与目标转速 (RPM)。' }],
      tips: ['检查「目标圈数」与「目标转速」输入框是否为正数。'],
      rec: null,
      sim: null,
    };
  }

  if (targetRpm > 1000) {
    issues.push({
      level: 'warn',
      text: `目标转速 ${targetRpm} RPM 超过常规步进工作区 (1000 RPM)，当前界面控制上限将按 1000 RPM 限幅。`,
    });
  }
  const effTargetRpm = Math.min(1000, targetRpm);

  // 1. Recommended RMS Run & Hold Current [mA]
  const loadCurrentFactor = { light: 0.68, medium: 0.78, heavy: 0.88 }[loadLevel] || 0.78;
  const speedBoost = effTargetRpm >= 450 ? 0.06 : 0.0;
  const silenceTrim = (driveMode === 'silent' && loadLevel === 'light') ? -0.05 : 0.0;
  const runRatio = Math.min(0.95, Math.max(0.50, loadCurrentFactor + speedBoost + silenceTrim));

  const runMa = Math.max(100, Math.round((ratedA * 1000 * runRatio) / 25) * 25);
  const holdRatio = smoothStyle === 'liquid' ? 0.32 : (loadLevel === 'heavy' ? 0.45 : 0.36);
  const holdMa = Math.max(100, Math.min(runMa, Math.round((runMa * holdRatio) / 25) * 25));
  const iholdDelay = smoothStyle === 'liquid' ? 10 : 8;

  // 2. Electromagnetic High-Speed Voltage & Available Pull-Out Torque Check
  const iRunA = runMa / 1000;
  const iPeak = iRunA * Math.SQRT2;
  const omegaM = (effTargetRpm / 60) * 2 * Math.PI;
  const omegaE = 50 * omegaM; // 200-step 1.8 deg motor = 50 pole pairs
  const cbemf = torqueNm / (2 * ratedA);
  const vResBemf = iPeak * rOhm + cbemf * omegaM;
  const vInd = omegaE * (lMh * 1e-3) * iPeak;
  const vReq = Math.hypot(vResBemf, vInd);
  const etaTorque = Math.min(1.0, volts / Math.max(0.1, vReq));
  const torquePct = Math.round(etaTorque * 100);

  // 3. StealthChop2 Duty & Mode Feasibility Check
  const pwmSumAtTarget = Math.round(ofs + (255 - ofs) * (effTargetRpm / maxPwmRpm));
  const pwmDutyPct = Math.min(199, Math.round((pwmSumAtTarget / 255) * 100));
  const safeSilentMaxRpm = Math.floor(maxPwmRpm * 0.85);

  let feasible = true;
  let severity = 'ok';

  if (driveMode === 'silent') {
    if (effTargetRpm > maxPwmRpm) {
      feasible = false;
      severity = 'err';
      const reqV = Math.min(56, Math.ceil(volts * (effTargetRpm / Math.max(1, safeSilentMaxRpm))));
      issues.push({
        level: 'err',
        text: `全程静音不可行：${effTargetRpm} RPM 超出当前 ${volts}V 下的静音饱和上限 (${maxPwmRpm} RPM)，预计 PWM 占空比需求达 ${pwmDutyPct}% (>100%)，高速必定失步！`,
      });
      tips.push(`方案 ①：将驱动模式改为「全程高转矩 (SpreadCycle)」或「智能双模切换」；`);
      tips.push(`方案 ②：将目标转速降至 ≤ ${safeSilentMaxRpm} RPM（留 15% 稳流裕量）；`);
      tips.push(`方案 ③：将主电源 HVIN 提高至 ≥ ${reqV} V（注意 P4-11 控制电仍须 ≤ 24V）。`);
    } else if (effTargetRpm > safeSilentMaxRpm) {
      severity = 'warn';
      const reqV = Math.min(56, Math.ceil(volts * (effTargetRpm / Math.max(1, safeSilentMaxRpm))));
      issues.push({
        level: 'warn',
        text: `静音裕量偏紧：${effTargetRpm} RPM 已达静音上限 (${maxPwmRpm} RPM) 的 ${Math.round((effTargetRpm / maxPwmRpm) * 100)}%，PWM 占空比约 ${pwmDutyPct}%，负载波动时存在失步风险。`,
      });
      tips.push(`若带载出现丢步，建议将转速降至 ≤ ${safeSilentMaxRpm} RPM、将 HVIN 升至 ${reqV}V，或改用「智能双模切换」。`);
    }
  }

  // High-speed inductive torque roll-off check (applies even in SpreadCycle!)
  const minEtaRequired = { light: 0.22, medium: 0.32, heavy: 0.45 }[loadLevel] || 0.32;
  if (etaTorque < minEtaRequired * 0.75) {
    feasible = false;
    severity = 'err';
    const reqV = Math.min(56, Math.ceil((vReq * minEtaRequired) * 1.1));
    issues.push({
      level: 'err',
      text: `高速电磁转矩不足：在 ${effTargetRpm} RPM 下绕组感抗压降达 ${vInd.toFixed(1)}V，可用保持转矩仅剩约 ${torquePct}%，无法支撑当前「${loadLevel === 'heavy' ? '重载' : '中/轻载'}」工况！`,
    });
    tips.push(`请将目标转速下调、改选低电感电机，或将 HVIN 母线电压提高至 ≥ ${reqV} V。`);
  } else if (etaTorque < minEtaRequired * 1.15) {
    if (severity === 'ok') severity = 'warn';
    issues.push({
      level: 'warn',
      text: `高速感抗衰减提示：${effTargetRpm} RPM 时总感应电压 ${vReq.toFixed(1)}V，可用转矩余量约 ${torquePct}%，已自动下调高速段主加速度 AMAX 防失步。`,
    });
  }

  // 4. Chopper & StealthChop2 Register Synthesis
  const isSmallMotor = sizeMm <= 35 || iRunA <= 1.1;
  const stealthEnabled = driveMode !== 'torque';
  let switchRpm = 0;
  if (driveMode === 'silent') {
    switchRpm = 0; // 0 = TPWMTHRS=0 -> StealthChop2 active across entire speed range!
  } else if (driveMode === 'hybrid') {
    switchRpm = isSmallMotor
      ? Math.min(240, Math.max(40, Math.round(safeSilentMaxRpm * 0.5 / 5) * 5))
      : Math.min(120, Math.max(35, Math.round(safeSilentMaxRpm * 0.4 / 5) * 5));
    // Avoid placing mode switch right on top of target cruise speed!
    if (Math.abs(switchRpm - effTargetRpm) < 25) {
      switchRpm = Math.max(35, Math.round((effTargetRpm * 0.6) / 5) * 5);
    }
  }

  const pwmFreq = isSmallMotor ? 1 : 0; // 1 = 35.1 kHz (low ripple for 28/35), 0 = 23.4 kHz (low MOSFET heat for 57/86)
  const tbl = inp.tbl !== undefined ? Number(inp.tbl) : (isSmallMotor ? 1 : 2);
  const toff = inp.toff !== undefined ? Number(inp.toff) : 3;
  const hstrt = inp.hstrt !== undefined ? Number(inp.hstrt) : 3;
  const hend = inp.hend !== undefined ? Number(inp.hend) : 3;
  const filtIsense = isSmallMotor ? 3 : 2;
  const tpfd = driveMode === 'silent' ? (isSmallMotor ? 2 : 3) : (isSmallMotor ? 3 : 4);

  // 5. SixPoint Acceleration & Deceleration Synthesis
  const baseAccelBySize = { 28: 8.0, 35: 6.5, 42: 5.0, 57: 3.4, 86: 2.2 };
  const baseA = baseAccelBySize[sizeMm] || 4.0;
  const loadAccScale = { light: 1.25, medium: 1.0, heavy: 0.62 }[loadLevel] || 1.0;
  const styleAccScale = { liquid: 0.48, balanced: 1.0, fast: 1.65 }[smoothStyle] || 1.0;
  const modeAccScale = driveMode === 'silent' ? 0.85 : 1.0; // StealthChop2 prefers gentler dI/dt
  const torqueAccScale = Math.max(0.30, Math.min(1.0, etaTorque * 1.1));

  const round1 = (v, minV = 0.2, maxV = 30) =>
    Number(Math.max(minV, Math.min(maxV, v)).toFixed(1));

  const amax = round1(baseA * loadAccScale * styleAccScale * modeAccScale * torqueAccScale, 0.3, 30);
  let v1 = Math.max(20, Math.min(250, Math.round((effTargetRpm * 0.25) / 5) * 5));
  if (driveMode === 'hybrid' && switchRpm > 0 && Math.abs(v1 - switchRpm) < 15) {
    // Stagger V1 inflection point away from StealthChop->SpreadCycle switchRpm
    v1 = Math.max(20, switchRpm + 25);
  }
  if (v1 >= effTargetRpm) {
    v1 = Math.max(15, Math.round((effTargetRpm * 0.4) / 5) * 5);
  }

  let a1;
  let dmax;
  let d1;
  if (smoothStyle === 'liquid') {
    // Gentle S-like launch and ultra-soft landing to suppress liquid sloshing
    a1 = round1(amax * 0.40, 0.2, 20);
    dmax = round1(amax * 0.95, 0.3, 30);
    d1 = round1(amax * 0.32, 0.2, 20);
  } else if (smoothStyle === 'fast' && etaTorque < 0.75) {
    // Torque-curve matched: accelerate harder below V1 where torque is 100%
    a1 = round1(amax * 1.35, 0.4, 20);
    dmax = round1(amax * 1.10, 0.4, 30);
    d1 = round1(amax * 1.40, 0.4, 20);
  } else {
    // Balanced industrial S-inflection (ratio ~2.2x avoids inflection jerk)
    a1 = round1(amax * 0.48, 0.3, 20);
    dmax = round1(amax * 1.00, 0.3, 30);
    d1 = round1(amax * 0.42, 0.3, 20);
  }

  // 6. Simulate Exact SixPoint Motion Trajectory over targetRevs
  const sim = simulateSixPoint({
    targetRevs,
    vmaxRpm: effTargetRpm,
    v1Rpm: v1,
    a1,
    amax,
    dmax,
    d1,
  });

  if (!sim.reachedVmax) {
    if (severity === 'ok') severity = 'warn';
    issues.push({
      level: 'warn',
      text: `行程受限提示：目标 ${targetRevs} 圈在当前加减速下呈「削顶三角形曲线」，实际最高转速仅能升至 ${sim.peakRpm.toFixed(0)} RPM（未达 ${effTargetRpm} RPM）。`,
    });
    tips.push(
      `若需在 ${targetRevs} 圈内达到 ${effTargetRpm} RPM：请将「柔顺风格」切为「高节拍」（主加速度需 ≥ ${sim.minAmaxToReach.toFixed(1)} rps²），或将行程增至 ≥ ${sim.minRevsForVmax.toFixed(1)} 圈。`
    );
  }

  if (severity === 'ok') {
    issues.push({
      level: 'ok',
      text: driveMode === 'silent'
        ? `参数校验通过：${effTargetRpm} RPM 全程静音占空比约 ${pwmDutyPct}%（上限 ${maxPwmRpm} RPM），高速转矩保持率 ${torquePct}%，匀速巡航 ${sim.cruiseRevs.toFixed(1)} 圈，预计总耗时 ${sim.totalTimeSec.toFixed(2)} 秒。`
        : `参数校验通过：${effTargetRpm} RPM 高速转矩保持率 ${torquePct}%，匀速巡航 ${sim.cruiseRevs.toFixed(1)} 圈，预计总耗时 ${sim.totalTimeSec.toFixed(2)} 秒。`,
    });
  }

  const rec = {
    targetRevs,
    vmaxRpm: effTargetRpm,
    v1Rpm: v1,
    a1,
    amax,
    dmax,
    d1,
    runMa,
    holdMa,
    iholdDelay,
    msteps: 256,
    intpol: true,
    stealthEnabled,
    switchRpm,
    pwmFreq,
    tpfd,
    toff,
    tbl,
    hstrt,
    hend,
    filtIsense,
    drvStrength: 2,
    pwmDutyPct,
    torquePct,
    maxPwmRpm,
  };

  return {
    feasible,
    severity,
    issues,
    tips,
    rec,
    sim,
  };
}

/**
 * Exact 6-segment piecewise kinematics solver for TMC5160 SixPoint ramp.
 */
export function simulateSixPoint({ targetRevs, vmaxRpm, v1Rpm, a1, amax, dmax, d1 }) {
  const vmax = vmaxRpm / 60; // rps
  const v1 = Math.min(vmax, Math.max(0, v1Rpm / 60));

  // Segment distances for full profile [revolutions]
  const dA1Full = v1 > 0 ? (v1 * v1) / (2 * a1) : 0;
  const dD1Full = v1 > 0 ? (v1 * v1) / (2 * d1) : 0;
  const dA2Full = vmax > v1 ? (vmax * vmax - v1 * v1) / (2 * amax) : 0;
  const dD2Full = vmax > v1 ? (vmax * vmax - v1 * v1) / (2 * dmax) : 0;

  const minRevsForVmax = dA1Full + dA2Full + dD2Full + dD1Full;
  // Approximate uniform AMAX needed if user wants to hit vmax within 75% of targetRevs
  const minAmaxToReach = (vmax * vmax) / Math.max(0.05, targetRevs * 0.8);

  let segs = []; // { dt, v0, v1, a, label }
  let reachedVmax = false;
  let peakRps = 0;
  let accelRevs = 0;
  let cruiseRevs = 0;
  let decelRevs = 0;

  if (targetRevs >= minRevsForVmax) {
    // Full 6-point profile with cruise plateau
    reachedVmax = true;
    peakRps = vmax;
    cruiseRevs = targetRevs - minRevsForVmax;
    accelRevs = dA1Full + dA2Full;
    decelRevs = dD2Full + dD1Full;

    if (v1 > 0) segs.push({ dt: v1 / a1, v0: 0, v1, label: 'A1' });
    if (vmax > v1) segs.push({ dt: (vmax - v1) / amax, v0: v1, v1: vmax, label: 'AMAX' });
    if (cruiseRevs > 0) segs.push({ dt: cruiseRevs / vmax, v0: vmax, v1: vmax, label: 'CRUISE' });
    if (vmax > v1) segs.push({ dt: (vmax - v1) / dmax, v0: vmax, v1, label: 'DMAX' });
    if (v1 > 0) segs.push({ dt: v1 / d1, v0: v1, v1: 0, label: 'D1' });
  } else if (targetRevs > dA1Full + dD1Full && vmax > v1) {
    // Reaches V1, peaks between V1 and VMAX
    const rem = targetRevs - (dA1Full + dD1Full);
    const inv2A = 1 / (2 * amax) + 1 / (2 * dmax);
    peakRps = Math.sqrt(v1 * v1 + rem / inv2A);
    accelRevs = dA1Full + (peakRps * peakRps - v1 * v1) / (2 * amax);
    decelRevs = targetRevs - accelRevs;

    if (v1 > 0) segs.push({ dt: v1 / a1, v0: 0, v1, label: 'A1' });
    segs.push({ dt: (peakRps - v1) / amax, v0: v1, v1: peakRps, label: 'AMAX' });
    segs.push({ dt: (peakRps - v1) / dmax, v0: peakRps, v1, label: 'DMAX' });
    if (v1 > 0) segs.push({ dt: v1 / d1, v0: v1, v1: 0, label: 'D1' });
  } else {
    // Very short stroke: peaks below V1 using A1 and D1 only
    const effA1 = v1 > 0 ? a1 : amax;
    const effD1 = v1 > 0 ? d1 : dmax;
    const inv2A = 1 / (2 * effA1) + 1 / (2 * effD1);
    peakRps = Math.sqrt(targetRevs / inv2A);
    accelRevs = (peakRps * peakRps) / (2 * effA1);
    decelRevs = targetRevs - accelRevs;

    segs.push({ dt: peakRps / effA1, v0: 0, v1: peakRps, label: 'A1' });
    segs.push({ dt: peakRps / effD1, v0: peakRps, v1: 0, label: 'D1' });
  }

  // Build knot points & dense curve samples for plotting
  const knots = [{ t: 0, rpm: 0, rev: 0 }];
  let tAcc = 0;
  let revAcc = 0;
  for (const s of segs) {
    tAcc += s.dt;
    revAcc += 0.5 * (s.v0 + s.v1) * s.dt;
    knots.push({ t: tAcc, rpm: s.v1 * 60, rev: revAcc, label: s.label });
  }

  return {
    reachedVmax,
    peakRpm: peakRps * 60,
    totalTimeSec: tAcc,
    accelRevs,
    cruiseRevs,
    decelRevs,
    minRevsForVmax,
    minAmaxToReach,
    knots,
  };
}

/**
 * Render calibrated simulated motion profile onto a 2D canvas.
 */
export function renderSimCurveCanvas(canvas, result) {
  if (!canvas) return;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const cssW = canvas.clientWidth || 340;
  const cssH = canvas.clientHeight || 138;
  canvas.width = Math.round(cssW * dpr);
  canvas.height = Math.round(cssH * dpr);
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, cssW, cssH);

  const pr = { x: 42, y: 14, w: cssW - 56, h: cssH - 36 };
  ctx.fillStyle = 'rgba(5, 9, 18, 0.78)';
  ctx.fillRect(pr.x, pr.y, pr.w, pr.h);
  ctx.strokeStyle = 'rgba(148, 163, 184, 0.22)';
  ctx.strokeRect(pr.x, pr.y, pr.w, pr.h);

  if (!result || !result.sim || !result.rec) {
    ctx.fillStyle = '#64748b';
    ctx.font = '11px "Microsoft YaHei", sans-serif';
    ctx.textAlign = 'center';
    ctx.fillText('输入有效圈数与转速后自动生成仿真曲线', pr.x + pr.w / 2, pr.y + pr.h / 2);
    return;
  }

  const { sim, rec } = result;
  const totalT = Math.max(0.05, sim.totalTimeSec);
  const yMax = Math.ceil(Math.max(rec.vmaxRpm, sim.peakRpm, 50) * 1.15 / 50) * 50;

  const px = (t) => pr.x + (t / totalT) * pr.w;
  const py = (rpm) => pr.y + pr.h - (Math.max(0, Math.min(yMax, rpm)) / yMax) * (pr.h - 4) - 2;

  // Grid & Axes
  ctx.font = '10px "JetBrains Mono", Consolas, monospace';
  for (let i = 0; i <= 3; i++) {
    const y = pr.y + (pr.h / 3) * i;
    ctx.strokeStyle = 'rgba(148, 163, 184, 0.10)';
    ctx.beginPath();
    ctx.moveTo(pr.x, y);
    ctx.lineTo(pr.x + pr.w, y);
    ctx.stroke();

    const val = Math.round(yMax * (1 - i / 3));
    ctx.fillStyle = '#94a3b8';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillText(`${val}`, pr.x - 5, y);
  }

  for (let i = 0; i <= 4; i++) {
    const x = pr.x + (pr.w / 4) * i;
    const tVal = (totalT * (i / 4)).toFixed(totalT < 2 ? 2 : 1);
    ctx.fillStyle = '#64748b';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    ctx.fillText(`${tVal}s`, x, pr.y + pr.h + 5);
  }

  // Optional StealthChop ceiling line or unreached target line
  if (rec.stealthEnabled && rec.maxPwmRpm <= yMax) {
    const yCeil = py(rec.maxPwmRpm);
    ctx.strokeStyle = 'rgba(248, 113, 113, 0.75)';
    ctx.setLineDash([4, 3]);
    ctx.beginPath();
    ctx.moveTo(pr.x, yCeil);
    ctx.lineTo(pr.x + pr.w, yCeil);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = '#f87171';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(`静音饱和上限 ${rec.maxPwmRpm} RPM`, pr.x + 6, Math.max(pr.y + 11, yCeil - 2));
  } else if (!sim.reachedVmax) {
    const yTgt = py(rec.vmaxRpm);
    ctx.strokeStyle = 'rgba(251, 191, 36, 0.65)';
    ctx.setLineDash([4, 3]);
    ctx.beginPath();
    ctx.moveTo(pr.x, yTgt);
    ctx.lineTo(pr.x + pr.w, yTgt);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = '#fbbf24';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(`目标 ${rec.vmaxRpm} RPM (行程不足未达)`, pr.x + 6, yTgt + 2);
  }

  // Mode switch line if hybrid
  if (rec.stealthEnabled && rec.switchRpm > 0 && rec.switchRpm < yMax) {
    const ySw = py(rec.switchRpm);
    ctx.strokeStyle = 'rgba(52, 211, 153, 0.45)';
    ctx.setLineDash([2, 3]);
    ctx.beginPath();
    ctx.moveTo(pr.x, ySw);
    ctx.lineTo(pr.x + pr.w, ySw);
    ctx.stroke();
    ctx.setLineDash([]);
  }

  // Area fill under simulated velocity curve
  const grad = ctx.createLinearGradient(0, pr.y, 0, pr.y + pr.h);
  const mainCol = !result.feasible ? '#f87171' : (rec.stealthEnabled ? '#34d399' : '#38bdf8');
  grad.addColorStop(0, !result.feasible ? 'rgba(248, 113, 113, 0.28)' : 'rgba(56, 189, 248, 0.26)');
  grad.addColorStop(1, 'rgba(56, 189, 248, 0.02)');

  ctx.beginPath();
  sim.knots.forEach((k, idx) => {
    if (idx === 0) ctx.moveTo(px(k.t), py(k.rpm));
    else ctx.lineTo(px(k.t), py(k.rpm));
  });
  ctx.closePath();
  ctx.fillStyle = grad;
  ctx.fill();

  // Velocity polyline
  ctx.beginPath();
  sim.knots.forEach((k, idx) => {
    if (idx === 0) ctx.moveTo(px(k.t), py(k.rpm));
    else ctx.lineTo(px(k.t), py(k.rpm));
  });
  ctx.strokeStyle = mainCol;
  ctx.lineWidth = 2.1;
  ctx.stroke();

  // Inflection knot dots
  sim.knots.forEach((k) => {
    ctx.fillStyle = k.rpm > 0 && k.rpm < sim.peakRpm ? '#fbbf24' : mainCol;
    ctx.beginPath();
    ctx.arc(px(k.t), py(k.rpm), 2.8, 0, Math.PI * 2);
    ctx.fill();
  });
}
