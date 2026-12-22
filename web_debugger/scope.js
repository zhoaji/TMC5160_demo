/**
 * Industrial-grade multi-channel real-time oscilloscope with calibrated X/Y axes,
 * interactive crosshair readout, pause/resume, timebase selection, and CSV export.
 */
export class IndustrialScope {
  constructor(canvas, tooltipEl) {
    this.canvas = canvas;
    this.tooltipEl = tooltipEl;
    this.ctx = canvas.getContext('2d');

    this.samples = [];          // { tMs, rpm, sg, ma, posRev, posDeg, stealth, fault }
    this.maxSamples = 1200;     // Up to 120s at 10Hz
    this.windowSec = 20;
    this.paused = false;
    this.frozenNowMs = 0;

    this.channels = {
      rpm: true,
      sg: true,
      ma: true,
      pos: false,
    };

    this.hoverX = null;
    this.plotRect = { x: 54, y: 12, w: 300, h: 120 };

    this._bindEvents();
    this.resize();
    this.draw();
  }

  _bindEvents() {
    window.addEventListener('resize', () => this.resize());
    this.canvas.addEventListener('mousemove', (e) => {
      const rect = this.canvas.getBoundingClientRect();
      this.hoverX = e.clientX - rect.left;
      this.draw();
    });
    this.canvas.addEventListener('mouseleave', () => {
      this.hoverX = null;
      if (this.tooltipEl) this.tooltipEl.style.display = 'none';
      this.draw();
    });
  }

  resize() {
    const parent = this.canvas.parentElement;
    if (!parent) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const cssW = Math.max(320, parent.clientWidth - 20);
    const cssH = 152;
    this.canvas.style.width = `${cssW}px`;
    this.canvas.style.height = `${cssH}px`;
    this.canvas.width = Math.round(cssW * dpr);
    this.canvas.height = Math.round(cssH * dpr);
    this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    this.cssW = cssW;
    this.cssH = cssH;
    this.plotRect = {
      x: 52,
      y: 12,
      w: Math.max(100, cssW - 108),
      h: Math.max(60, cssH - 36),
    };
    this.draw();
  }

  push(sample) {
    if (this.paused) return;
    const now = performance.now();
    this.samples.push({
      tMs: now,
      rpm: Number(sample.rpm) || 0,
      sg: Number(sample.sg) || 0,
      ma: Number(sample.ma) || 0,
      posRev: Number(sample.posRev) || 0,
      posDeg: Number(sample.posDeg) || 0,
      stealth: Boolean(sample.stealth),
      fault: Boolean(sample.fault),
    });
    if (this.samples.length > this.maxSamples) {
      this.samples.shift();
    }
    this.draw();
  }

  setPaused(p) {
    this.paused = p;
    if (p) {
      this.frozenNowMs = this.samples.length ? this.samples[this.samples.length - 1].tMs : performance.now();
    }
    this.draw();
  }

  setWindowSec(sec) {
    this.windowSec = sec;
    this.draw();
  }

  setChannel(name, enabled) {
    if (name in this.channels) {
      this.channels[name] = enabled;
      this.draw();
    }
  }

  clear() {
    this.samples = [];
    this.hoverX = null;
    if (this.tooltipEl) this.tooltipEl.style.display = 'none';
    this.draw();
  }

  exportCsv() {
    if (!this.samples.length) return;
    const t0 = this.samples[0].tMs;
    const rows = ['time_s,rpm,pos_rev,pos_deg,current_ma,sg,mode,fault'];
    for (const s of this.samples) {
      rows.push(
        `${((s.tMs - t0) / 1000).toFixed(3)},${s.rpm.toFixed(2)},${s.posRev.toFixed(3)},` +
        `${s.posDeg.toFixed(2)},${s.ma},${s.sg},${s.stealth ? 'StealthChop2' : 'SpreadCycle'},${s.fault ? 1 : 0}`
      );
    }
    const blob = new Blob([rows.join('\n')], { type: 'text/csv;charset=utf-8;' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `motodrive_scope_${new Date().toISOString().replace(/[:.]/g, '-')}.csv`;
    a.click();
    URL.revokeObjectURL(url);
  }

  _niceRpmScale(peak) {
    const steps = [100, 200, 300, 500, 800, 1000];
    for (const s of steps) {
      if (peak <= s * 0.92) return s;
    }
    return 1000;
  }

  _niceMaScale(peak) {
    const steps = [1000, 2000, 3000, 5000, 10000];
    for (const s of steps) {
      if (peak <= s * 0.92) return s;
    }
    return 10000;
  }

  draw() {
    const ctx = this.ctx;
    const w = this.cssW || 460;
    const h = this.cssH || 152;
    const pr = this.plotRect;

    ctx.clearRect(0, 0, w, h);

    // Plot background
    ctx.fillStyle = 'rgba(5, 9, 18, 0.72)';
    ctx.fillRect(pr.x, pr.y, pr.w, pr.h);

    const nowMs = this.paused
      ? this.frozenNowMs
      : (this.samples.length ? this.samples[this.samples.length - 1].tMs : performance.now());
    const minMs = nowMs - this.windowSec * 1000;
    const visible = this.samples.filter((s) => s.tMs >= minMs);

    // Dynamic nice scales
    const peakRpm = visible.reduce((m, s) => Math.max(m, Math.abs(s.rpm)), 0);
    const peakMa = visible.reduce((m, s) => Math.max(m, s.ma), 0);
    const rpmScale = this._niceRpmScale(peakRpm);
    const maScale = this._niceMaScale(peakMa);

    let posMin = 0;
    let posMax = 1;
    if (visible.length) {
      posMin = visible.reduce((m, s) => Math.min(m, s.posRev), visible[0].posRev);
      posMax = visible.reduce((m, s) => Math.max(m, s.posRev), visible[0].posRev);
      if (posMax - posMin < 0.5) {
        const mid = (posMax + posMin) / 2;
        posMin = mid - 0.5;
        posMax = mid + 0.5;
      }
    }

    const mapX = (tMs) => pr.x + ((tMs - minMs) / (this.windowSec * 1000)) * pr.w;
    const mapRpmY = (v) => pr.y + pr.h * 0.5 - (Math.max(-rpmScale, Math.min(rpmScale, v)) / rpmScale) * (pr.h * 0.46);
    const mapSgY = (v) => pr.y + pr.h - (Math.max(0, Math.min(1023, v)) / 1023) * (pr.h - 4) - 2;
    const mapMaY = (v) => pr.y + pr.h - (Math.max(0, Math.min(maScale, v)) / maScale) * (pr.h - 4) - 2;
    const mapPosY = (v) => pr.y + pr.h - ((v - posMin) / (posMax - posMin)) * (pr.h - 8) - 4;

    // Horizontal grid & Y-axis labels
    ctx.font = '10px "JetBrains Mono", Consolas, monospace';
    ctx.textBaseline = 'middle';
    const yDivs = 4;
    for (let i = 0; i <= yDivs; i++) {
      const y = pr.y + (pr.h / yDivs) * i;
      const isZero = i === 2;
      ctx.strokeStyle = isZero ? 'rgba(148, 163, 184, 0.28)' : 'rgba(148, 163, 184, 0.11)';
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(pr.x, y);
      ctx.lineTo(pr.x + pr.w, y);
      ctx.stroke();

      // Left axis: RPM
      const rpmVal = Math.round(rpmScale * (1 - (2 * i) / yDivs));
      ctx.fillStyle = '#38bdf8';
      ctx.textAlign = 'right';
      ctx.fillText(`${rpmVal > 0 ? '+' : ''}${rpmVal}`, pr.x - 6, y);

      // Right axis: SG (top/mid/bot) or mA
      ctx.textAlign = 'left';
      if (this.channels.sg) {
        const sgVal = Math.round(1023 * (1 - i / yDivs));
        ctx.fillStyle = '#fbbf24';
        ctx.fillText(`${sgVal}`, pr.x + pr.w + 6, y);
      } else {
        const maVal = Math.round(maScale * (1 - i / yDivs));
        ctx.fillStyle = '#34d399';
        ctx.fillText(`${maVal}`, pr.x + pr.w + 6, y);
      }
    }

    // Vertical grid & X-axis time labels
    const xDivs = 4;
    ctx.textBaseline = 'top';
    ctx.textAlign = 'center';
    for (let i = 0; i <= xDivs; i++) {
      const x = pr.x + (pr.w / xDivs) * i;
      ctx.strokeStyle = 'rgba(148, 163, 184, 0.11)';
      ctx.beginPath();
      ctx.moveTo(x, pr.y);
      ctx.lineTo(x, pr.y + pr.h);
      ctx.stroke();

      const secAgo = Math.round(this.windowSec * (1 - i / xDivs));
      ctx.fillStyle = '#64748b';
      ctx.fillText(secAgo === 0 ? '0s' : `-${secAgo}s`, x, pr.y + pr.h + 5);
    }

    // Axis unit captions
    ctx.fillStyle = '#38bdf8';
    ctx.textAlign = 'left';
    ctx.fillText('RPM', 4, pr.y + pr.h + 5);
    ctx.fillStyle = this.channels.sg ? '#fbbf24' : '#34d399';
    ctx.textAlign = 'right';
    ctx.fillText(this.channels.sg ? 'SG' : 'mA', w - 4, pr.y + pr.h + 5);

    // Plot border
    ctx.strokeStyle = 'rgba(148, 163, 184, 0.24)';
    ctx.strokeRect(pr.x, pr.y, pr.w, pr.h);

    // Draw series clipped to plot area
    ctx.save();
    ctx.beginPath();
    ctx.rect(pr.x, pr.y, pr.w, pr.h);
    ctx.clip();

    const drawTrace = (color, getY, width = 1.7) => {
      if (visible.length < 2) return;
      ctx.strokeStyle = color;
      ctx.lineWidth = width;
      ctx.beginPath();
      for (let i = 0; i < visible.length; i++) {
        const x = mapX(visible[i].tMs);
        const y = getY(visible[i]);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.stroke();
    };

    if (this.channels.pos) drawTrace('#a78bfa', (s) => mapPosY(s.posRev), 1.4);
    if (this.channels.ma) drawTrace('#34d399', (s) => mapMaY(s.ma), 1.6);
    if (this.channels.sg) drawTrace('#fbbf24', (s) => mapSgY(s.sg), 1.6);
    if (this.channels.rpm) drawTrace('#38bdf8', (s) => mapRpmY(s.rpm), 2.0);

    // Hover crosshair & snap-to-sample
    if (this.hoverX !== null && this.hoverX >= pr.x && this.hoverX <= pr.x + pr.w && visible.length) {
      const targetMs = minMs + ((this.hoverX - pr.x) / pr.w) * (this.windowSec * 1000);
      let nearest = visible[0];
      let bestDist = Math.abs(visible[0].tMs - targetMs);
      for (const s of visible) {
        const d = Math.abs(s.tMs - targetMs);
        if (d < bestDist) {
          bestDist = d;
          nearest = s;
        }
      }

      const cx = mapX(nearest.tMs);
      ctx.strokeStyle = 'rgba(226, 232, 240, 0.5)';
      ctx.setLineDash([4, 3]);
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(cx, pr.y);
      ctx.lineTo(cx, pr.y + pr.h);
      ctx.stroke();
      ctx.setLineDash([]);

      const drawDot = (color, y) => {
        ctx.fillStyle = color;
        ctx.beginPath();
        ctx.arc(cx, y, 3.5, 0, Math.PI * 2);
        ctx.fill();
      };
      if (this.channels.rpm) drawDot('#38bdf8', mapRpmY(nearest.rpm));
      if (this.channels.sg) drawDot('#fbbf24', mapSgY(nearest.sg));
      if (this.channels.ma) drawDot('#34d399', mapMaY(nearest.ma));
      if (this.channels.pos) drawDot('#a78bfa', mapPosY(nearest.posRev));

      if (this.tooltipEl) {
        const dtSec = ((nearest.tMs - nowMs) / 1000).toFixed(1);
        this.tooltipEl.innerHTML =
          `<b>t = ${dtSec}s</b> · ${nearest.stealth ? 'StealthChop2' : 'SpreadCycle'}<br>` +
          `<span style="color:#38bdf8">RPM: ${nearest.rpm.toFixed(1)}</span> · ` +
          `<span style="color:#fbbf24">SG: ${nearest.sg}</span> · ` +
          `<span style="color:#34d399">${nearest.ma} mA</span><br>` +
          `<span style="color:#a78bfa">位置: ${nearest.posRev.toFixed(2)} 圈 (${nearest.posDeg.toFixed(1)}°)</span>`;
        this.tooltipEl.style.display = 'block';
        const tipX = Math.min(w - 220, Math.max(pr.x + 8, cx + 12));
        this.tooltipEl.style.left = `${tipX}px`;
        this.tooltipEl.style.top = '34px';
      }
    }

    ctx.restore();
  }
}
