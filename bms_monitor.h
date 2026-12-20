// ─────────────────────────────────────────────────────────────
// Tesla Model 3/Y 只读 BMS 电池健康与 SoH 监控模块
// 仅解析 CAN RX 帧（0x132 / 0x292 / 0x332 / 0x352 / 0x3D2），绝不发送任何 CAN 帧，绝不写 Flash。
// ─────────────────────────────────────────────────────────────
#pragma once

#include <Arduino.h>
#include <stdint.h>

static portMUX_TYPE bmsMonitorMux = portMUX_INITIALIZER_UNLOCKED;

struct BmsSnapshot {
  bool has132, has292, has332V, has332T, has352, has3D2, is352Mux, has392Bol;
  uint32_t ms132, ms292, ms332V, ms332T, ms352, ms3D2;
  // 0x132
  uint16_t voltRaw;      // 0.01 V
  int16_t currRaw;       // -0.1 A
  // 0x292 / 0x392
  uint16_t socMinRaw;    // 0.1 %
  uint16_t socUiRaw;     // 0.1 %
  uint16_t socMaxRaw;    // 0.1 %
  uint16_t socAveRaw;    // 0.1 %
  uint16_t bolEnergyRaw; // 0.1 kWh (新固件 0x392 mux1 优先，老固件回落 0x292)
  // 0x352（统一换算为 0.01 kWh，兼容 2021+ mux 格式与老款 11-bit 格式）
  uint16_t fullPackKwhX100;
  uint16_t remainKwhX100;
  uint16_t expectedKwhX100;
  uint16_t idealKwhX100;
  uint16_t bufferKwhX100;
  // 0x332
  uint16_t cellMaxRaw;   // 0.002 V
  uint16_t cellMinRaw;   // 0.002 V
  uint8_t cellMaxNum;
  uint8_t cellMinNum;
  uint8_t tempMaxRaw;    // 0.5 C - 40
  uint8_t tempMinRaw;    // 0.5 C - 40
  // 0x3D2
  uint32_t totalDisRaw;  // 0.001 kWh
  uint32_t totalChgRaw;  // 0.001 kWh
};

static BmsSnapshot bmsState = {};

static inline uint32_t bmsBitsLE(const uint8_t *d, uint8_t startBit, uint8_t bitLen) {
  uint64_t raw = 0;
  for (int i = 7; i >= 0; --i) raw = (raw << 8) | d[i];
  const uint64_t mask = (bitLen >= 32) ? 0xFFFFFFFFULL : ((1ULL << bitLen) - 1ULL);
  return (uint32_t)((raw >> startBit) & mask);
}

static inline void bmsObserveFrame(uint16_t id, const uint8_t *d, uint8_t dlc, bool isVehicleBus = true) {
  if (id != 0x132u && id != 0x292u && id != 0x332u && id != 0x352u && id != 0x392u && id != 0x3D2u) return;
  if (!d) return;
  uint8_t buf[8] = {};
  const uint8_t n = dlc > 8u ? 8u : dlc;
  for (uint8_t i = 0; i < n; ++i) buf[i] = d[i];
  const uint32_t now = (uint32_t)millis();

  portENTER_CRITICAL(&bmsMonitorMux);
  switch (id) {
    case 0x132u:
      if (dlc >= 4u) {
        bmsState.voltRaw = (uint16_t)bmsBitsLE(buf, 0, 16);
        bmsState.currRaw = (int16_t)bmsBitsLE(buf, 16, 16);
        bmsState.has132 = true;
        bmsState.ms132 = now;
      }
      break;
    case 0x292u:
      if (dlc >= 7u) {
        bmsState.socMinRaw = (uint16_t)bmsBitsLE(buf, 0, 10);
        bmsState.socUiRaw = (uint16_t)bmsBitsLE(buf, 10, 10);
        bmsState.socMaxRaw = (uint16_t)bmsBitsLE(buf, 20, 10);
        bmsState.socAveRaw = (uint16_t)bmsBitsLE(buf, 30, 10);
        const uint16_t legacyBol = (uint16_t)bmsBitsLE(buf, 40, 10);
        if (!bmsState.has392Bol && legacyBol >= 350u && legacyBol <= 1200u) {
          bmsState.bolEnergyRaw = legacyBol;
        }
        bmsState.has292 = true;
        bmsState.ms292 = now;
      }
      break;
    case 0x392u:
      // 2021+ 新固件 BMS_packConfig (Vehicle/Body CAN): mux==1 的 bit 40..49 为出厂标称容量 (0.1 kWh)
      if (isVehicleBus && dlc >= 7u && buf[0] == 1u) {
        const uint16_t newBol = (uint16_t)(((uint16_t)(buf[6] & 0x03u) << 8) | buf[5]);
        if (newBol >= 350u && newBol <= 1200u) {
          bmsState.bolEnergyRaw = newBol;
          bmsState.has392Bol = true;
        }
      }
      break;
    case 0x352u:
      if (dlc >= 8u) {
        const uint8_t mux = buf[0] & 0x03u;
        const uint16_t legacyFp = (uint16_t)bmsBitsLE(buf, 0, 11);
        // 新版 2021+ 多路复用 0x352 的 buf[0] 为 0/1/2 且低 11 位 < 10；老款扁平格式低 11 位为满充容量 (>=300)
        if (buf[0] <= 0x02u && legacyFp < 10u) {
          bmsState.is352Mux = true;
        }
        if (bmsState.is352Mux) {
          if (mux == 0u) {
            const uint16_t fpRaw = (uint16_t)(((uint16_t)buf[3] << 8) | buf[2]);
            const uint16_t remRaw = (uint16_t)(((uint16_t)buf[5] << 8) | buf[4]);
            const uint16_t idealRaw = (uint16_t)(((uint16_t)buf[7] << 8) | buf[6]);
            bmsState.fullPackKwhX100 = (uint16_t)(fpRaw * 2u);    // 0.02 kWh -> 0.01 kWh
            bmsState.remainKwhX100 = (uint16_t)(remRaw * 2u);
            bmsState.idealKwhX100 = (uint16_t)(idealRaw * 2u);
            bmsState.has352 = true;
            bmsState.ms352 = now;
          } else if (mux == 1u) {
            const uint16_t bufRaw = (uint16_t)(((uint16_t)buf[3] << 8) | buf[2]);
            const uint16_t expRaw = (uint16_t)(((uint16_t)buf[5] << 8) | buf[4]);
            bmsState.bufferKwhX100 = bufRaw;                      // 0.01 kWh
            bmsState.expectedKwhX100 = (uint16_t)(expRaw * 2u);
            bmsState.has352 = true;
            bmsState.ms352 = now;
          }
        } else if (legacyFp >= 200u && legacyFp <= 1300u) {
          bmsState.fullPackKwhX100 = (uint16_t)(legacyFp * 10u);  // 0.1 kWh -> 0.01 kWh
          bmsState.remainKwhX100 = (uint16_t)(bmsBitsLE(buf, 11, 11) * 10u);
          bmsState.expectedKwhX100 = (uint16_t)(bmsBitsLE(buf, 22, 11) * 10u);
          bmsState.idealKwhX100 = (uint16_t)(bmsBitsLE(buf, 33, 11) * 10u);
          bmsState.bufferKwhX100 = (uint16_t)(bmsBitsLE(buf, 55, 8) * 10u);
          bmsState.has352 = true;
          bmsState.ms352 = now;
        }
      }
      break;
    case 0x332u:
      if (dlc >= 6u) {
        const uint8_t mux = (uint8_t)bmsBitsLE(buf, 0, 2);
        if (mux == 0u) {
          bmsState.tempMaxRaw = (uint8_t)bmsBitsLE(buf, 16, 8);
          bmsState.tempMinRaw = (uint8_t)bmsBitsLE(buf, 24, 8);
          bmsState.has332T = true;
          bmsState.ms332T = now;
        } else if (mux == 1u) {
          bmsState.cellMaxRaw = (uint16_t)bmsBitsLE(buf, 2, 12);
          bmsState.cellMinRaw = (uint16_t)bmsBitsLE(buf, 16, 12);
          bmsState.cellMaxNum = (uint8_t)(bmsBitsLE(buf, 32, 7) + 1u);
          bmsState.cellMinNum = (uint8_t)(bmsBitsLE(buf, 40, 7) + 1u);
          bmsState.has332V = true;
          bmsState.ms332V = now;
        }
      }
      break;
    case 0x3D2u:
      if (dlc >= 8u) {
        bmsState.totalDisRaw = bmsBitsLE(buf, 0, 32);
        bmsState.totalChgRaw = bmsBitsLE(buf, 32, 32);
        bmsState.has3D2 = true;
        bmsState.ms3D2 = now;
      }
      break;
    default:
      break;
  }
  portEXIT_CRITICAL(&bmsMonitorMux);
}

static String bmsStatusJson() {
  BmsSnapshot s = {};
  portENTER_CRITICAL(&bmsMonitorMux);
  s = bmsState;
  portEXIT_CRITICAL(&bmsMonitorMux);
  const uint32_t now = (uint32_t)millis();

  const float voltageV = s.voltRaw * 0.01f;
  const float currentA = -(s.currRaw * 0.1f);
  const float powerKw = (voltageV * currentA) * 0.001f;
  const float fullKwh = s.fullPackKwhX100 * 0.01f;
  const float remainKwh = s.remainKwhX100 * 0.01f;
  const float bufferKwh = s.bufferKwhX100 * 0.01f;
  const float bolKwh = s.bolEnergyRaw * 0.1f;
  const float cellMaxV = s.cellMaxRaw * 0.002f;
  const float cellMinV = s.cellMinRaw * 0.002f;
  const int32_t cellDeltaMv = (int32_t)s.cellMaxRaw * 2 - (int32_t)s.cellMinRaw * 2;
  const float tempMaxC = s.tempMaxRaw * 0.5f - 40.0f;
  const float tempMinC = s.tempMinRaw * 0.5f - 40.0f;

  char buf[768];
  snprintf(buf, sizeof(buf),
    "{\"has132\":%s,\"has292\":%s,\"has332V\":%s,\"has332T\":%s,\"has352\":%s,\"has3D2\":%s,"
    "\"age352Ms\":%lu,\"voltageV\":%.2f,\"currentA\":%.1f,\"powerKw\":%.2f,"
    "\"socUi\":%.1f,\"socAve\":%.1f,\"socMin\":%.1f,\"socMax\":%.1f,\"bolKwh\":%.1f,"
    "\"fullPackKwh\":%.1f,\"remainKwh\":%.1f,\"bufferKwh\":%.1f,"
    "\"cellMaxV\":%.3f,\"cellMinV\":%.3f,\"cellDeltaMv\":%ld,\"cellMaxNum\":%u,\"cellMinNum\":%u,"
    "\"tempMaxC\":%.1f,\"tempMinC\":%.1f,"
    "\"totalDisKwh\":%.1f,\"totalChgKwh\":%.1f}",
    s.has132 ? "true" : "false", s.has292 ? "true" : "false",
    s.has332V ? "true" : "false", s.has332T ? "true" : "false",
    s.has352 ? "true" : "false", s.has3D2 ? "true" : "false",
    (unsigned long)(s.has352 ? (now - s.ms352) : 0u),
    voltageV, currentA, powerKw,
    s.socUiRaw * 0.1f, s.socAveRaw * 0.1f, s.socMinRaw * 0.1f, s.socMaxRaw * 0.1f, bolKwh,
    fullKwh, remainKwh, bufferKwh,
    cellMaxV, cellMinV, (long)cellDeltaMv, (unsigned)s.cellMaxNum, (unsigned)s.cellMinNum,
    tempMaxC, tempMinC,
    s.totalDisRaw * 0.001, s.totalChgRaw * 0.001
  );
  return String(buf);
}

static const char BMS_PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>电池健康体检 (BMS SoH)</title>
<style>
:root{--bg:#0f1115;--card:#181c24;--fg:#f2f4f8;--sub:#8f98a8;--ok:#22c55e;--warn:#f59e0b;--bad:#ef4444;--line:#262c38;--acc:#3b82f6}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font-family:-apple-system,BlinkMacSystemFont,"PingFang SC",sans-serif;padding:14px;max-width:560px;margin:0 auto}
.top{display:flex;align-items:center;justify-content:space-between;margin-bottom:14px}
.top a{color:var(--acc);text-decoration:none;font-size:14px;padding:6px 10px;border:1px solid var(--line);border-radius:10px}
.title{font-size:18px;font-weight:700}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:14px;margin-bottom:12px}
.hero{display:flex;justify-content:space-between;align-items:baseline;gap:12px}
.big{font-size:36px;font-weight:800;letter-spacing:-0.5px}
.badge{font-size:12px;padding:4px 9px;border-radius:999px;font-weight:600;background:#1f2937;color:var(--sub)}
.badge.ok{background:rgba(34,197,94,.16);color:var(--ok)}.badge.warn{background:rgba(245,158,11,.16);color:var(--warn)}.badge.bad{background:rgba(239,68,68,.16);color:var(--bad)}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:10px}
.kv{background:#12151c;border:1px solid var(--line);border-radius:10px;padding:10px}
.k{font-size:12px;color:var(--sub);margin-bottom:4px}.v{font-size:18px;font-weight:700}
.row{display:flex;justify-content:space-between;align-items:center;padding:8px 0;border-bottom:1px solid var(--line);font-size:14px}
.row:last-child{border-bottom:none}
select{background:#12151c;color:var(--fg);border:1px solid var(--line);border-radius:8px;padding:6px 8px;font-size:13px}
.note{font-size:12px;color:var(--sub);line-height:1.5;margin-top:6px}
</style>
</head>
<body>
<div class="top"><a href="/">‹ 返回控制台</a><div class="title">电池健康 (BMS)</div><span class="badge" id="live">等待数据</span></div>

<div class="card">
  <div class="hero">
    <div><div class="k">电池健康度 (SoH)</div><div class="big" id="soh">—</div></div>
    <div style="text-align:right"><div class="k">估算衰减</div><div class="v" id="deg">—</div></div>
  </div>
  <div class="row" style="margin-top:8px">
    <span class="k" style="margin:0">出厂标称容量参考</span>
    <select id="capSel">
      <option value="auto">自动读取车端出厂值 (0x392/0x292)</option>
      <option value="55">55.0 kWh (标准续航旧款)</option>
      <option value="60">60.0 kWh (60度磷酸铁锂)</option>
      <option value="62.5">62.5 kWh (62度磷酸铁锂)</option>
      <option value="75">75.0 kWh (75度三元长续航)</option>
      <option value="78.4">78.4 kWh (LG 78度三元)</option>
      <option value="82">82.0 kWh (松下 82度三元)</option>
    </select>
  </div>
  <div class="grid">
    <div class="kv"><div class="k">当前满充容量</div><div class="v" id="full">—</div></div>
    <div class="kv"><div class="k">车端出厂容量</div><div class="v" id="bol">—</div></div>
    <div class="kv"><div class="k">当前剩余电量</div><div class="v" id="rem">—</div></div>
    <div class="kv"><div class="k">底层缓冲电量</div><div class="v" id="buf">—</div></div>
  </div>
</div>

<div class="card">
  <div class="hero"><div class="k" style="font-size:14px;font-weight:600;color:var(--fg)">电芯一致性与温度</div><span class="badge" id="deltaBadge">—</span></div>
  <div class="grid">
    <div class="kv"><div class="k">电芯压差</div><div class="v" id="delta">—</div></div>
    <div class="kv"><div class="k">表显 / 平均 SOC</div><div class="v" id="soc">—</div></div>
    <div class="kv"><div class="k">最高单体电压</div><div class="v" id="cmax">—</div></div>
    <div class="kv"><div class="k">最低单体电压</div><div class="v" id="cmin">—</div></div>
    <div class="kv"><div class="k">最高电芯温度</div><div class="v" id="tmax">—</div></div>
    <div class="kv"><div class="k">最低电芯温度</div><div class="v" id="tmin">—</div></div>
  </div>
</div>

<div class="card">
  <div class="k" style="font-size:14px;font-weight:600;color:var(--fg)">实时高压与历史充放电</div>
  <div class="grid">
    <div class="kv"><div class="k">高压总电压</div><div class="v" id="volt">—</div></div>
    <div class="kv"><div class="k">实时功率 / 电流</div><div class="v" id="pwr">—</div></div>
    <div class="kv"><div class="k">累计总充电量</div><div class="v" id="chg">—</div></div>
    <div class="kv"><div class="k">累计总放电量</div><div class="v" id="dis">—</div></div>
  </div>
  <div class="note">纯只读 CAN 监听（0x132 / 0x292 / 0x332 / 0x352 / 0x3D2），不向车辆发送任何报文。</div>
</div>

<script>
const $=id=>document.getElementById(id);
const sel=$('capSel');
sel.value=localStorage.getItem('bmsCapRef')||'auto';
sel.onchange=()=>{localStorage.setItem('bmsCapRef',sel.value);poll();};
async function poll(){
  try{
    const r=await fetch('/api/bms/status');
    const d=await r.json();
    const ok=d.has352||d.has132||d.has292;
    $('live').textContent=ok?'实时更新中':'等待车辆唤醒';
    $('live').className='badge '+(ok?'ok':'warn');
    if(d.has352){
      $('full').textContent=d.fullPackKwh.toFixed(1)+' kWh';
      $('rem').textContent=d.remainKwh.toFixed(1)+' kWh';
      $('buf').textContent=d.bufferKwh.toFixed(1)+' kWh';
    }
    if(d.has292||d.bolKwh>10){
      $('bol').textContent=d.bolKwh>10?(d.bolKwh.toFixed(1)+' kWh'):'—';
      if(d.has292)$('soc').textContent=d.socUi.toFixed(1)+'% / '+d.socAve.toFixed(1)+'%';
    }
    const refCap=(sel.value==='auto')?(d.bolKwh>20?d.bolKwh:0):parseFloat(sel.value);
    if(d.has352&&refCap>20){
      const soh=Math.min(100,(d.fullPackKwh/refCap)*100);
      const deg=Math.max(0,100-soh);
      $('soh').textContent=soh.toFixed(1)+'%';
      $('soh').style.color=soh>=90?'var(--ok)':(soh>=80?'var(--warn)':'var(--bad)');
      $('deg').textContent='-'+deg.toFixed(1)+'%';
    }else{$('soh').textContent='—';$('deg').textContent='请选择容量';}
    if(d.has332V){
      $('delta').textContent=d.cellDeltaMv+' mV';
      $('cmax').textContent=d.cellMaxV.toFixed(3)+' V (#'+d.cellMaxNum+')';
      $('cmin').textContent=d.cellMinV.toFixed(3)+' V (#'+d.cellMinNum+')';
      const b=$('deltaBadge');
      if(d.cellDeltaMv<=15){b.textContent='一致性极佳';b.className='badge ok';}
      else if(d.cellDeltaMv<=30){b.textContent='一致性良好';b.className='badge warn';}
      else{b.textContent='压差偏大';b.className='badge bad';}
    }
    if(d.has332T){
      $('tmax').textContent=d.tempMaxC.toFixed(1)+' °C';
      $('tmin').textContent=d.tempMinC.toFixed(1)+' °C';
    }
    if(d.has132){
      $('volt').textContent=d.voltageV.toFixed(1)+' V';
      $('pwr').textContent=d.powerKw.toFixed(1)+' kW / '+d.currentA.toFixed(1)+' A';
    }
    if(d.has3D2){
      $('chg').textContent=d.totalChgKwh.toFixed(0)+' kWh';
      $('dis').textContent=d.totalDisKwh.toFixed(0)+' kWh';
    }
  }catch(e){$('live').textContent='连接断开';$('live').className='badge bad';}
}
poll();setInterval(poll,1000);
</script>
</body>
</html>)HTML";
