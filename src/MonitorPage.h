#pragma once

static constexpr char monitorPage[] = R"BIOWIN(<!doctype html>
<html lang="sv">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="theme-color" content="#101619">
  <title>BioWIN Exklusiv</title>
  <style>
    :root{color-scheme:dark;--bg:#101619;--surface:#182226;--raised:#1e2b30;--edge:#344548;
      --ink:#f1f5ef;--muted:#a9bab9;--green:#b7e191;--blue:#b9daef;--amber:#fac490;--red:#ffc7bd}
    *{box-sizing:border-box}
    [hidden]{display:none!important}
    body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,sans-serif}
    .wrap{width:min(100% - 48px, 980px);margin:0 auto}
    header{border-bottom:1px solid var(--edge);background:#121c1f}
    .mast{display:flex;justify-content:space-between;align-items:center;gap:16px;padding:24px 0 20px}
    h1,h2,p,dl,dd{margin:0}
    h1{font-size:clamp(1.45rem,4vw,2rem);line-height:1.15;letter-spacing:-.04em}
    .links{display:flex;align-items:center;gap:8px;white-space:nowrap}
    .indicator,time{font-size:.77rem;font-variant-numeric:tabular-nums;color:var(--muted)}
    .indicator{border:1px solid var(--edge);padding:3px 8px;border-radius:20px}
    .indicator[data-up="true"]{color:var(--green);border-color:#486044}
    .indicator[data-up="false"]{color:var(--amber);border-color:#765839}
    .indicator::before{content:"";display:inline-block;width:6px;height:6px;margin-right:6px;
      border-radius:50%;background:currentColor;vertical-align:1px}
    time{margin-left:5px}
    nav{display:flex;gap:6px}
    button{font:inherit}
    nav button{border:1px solid transparent;border-bottom:0;border-radius:8px 8px 0 0;
      padding:10px 18px;background:transparent;color:var(--muted);cursor:pointer}
    nav button[aria-pressed="true"]{background:var(--bg);border-color:var(--edge);color:var(--ink);
      box-shadow:0 1px var(--bg)}
    nav button:hover{color:var(--ink)}
    nav button:focus-visible{outline:2px solid var(--green);outline-offset:-3px}
    main{padding-block:26px 36px}
    .connection{margin-bottom:14px;color:var(--amber);font-size:.88rem}
    .panel{border:1px solid var(--edge);border-radius:11px;background:var(--surface)}
    .panel h2,.tile dt,.label{color:var(--muted);font-size:.88rem;font-weight:600}
    .power{padding:21px 24px;margin-bottom:12px;background:linear-gradient(110deg,#223127,#182226 68%)}
    .power-heading{display:flex;justify-content:space-between;align-items:flex-end;gap:16px}
    .state{margin-top:5px;font-weight:650;font-size:1.02rem;overflow-wrap:anywhere}
    .power-reading{font-size:clamp(2rem,7vw,3rem);line-height:1;font-weight:690;letter-spacing:-.06em;color:var(--green)}
    progress{display:block;width:100%;height:7px;margin-top:18px;border:0;border-radius:8px;
      overflow:hidden;appearance:none;background:#35433d;color:var(--green)}
    progress::-webkit-progress-bar{background:#35433d}
    progress::-webkit-progress-value{background:var(--green);border-radius:8px}
    progress::-moz-progress-bar{background:var(--green);border-radius:8px}
    .tiles{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:12px}
    .tile{min-width:0;padding:16px 18px}
    .tile dd{margin-top:7px;font-size:clamp(1.35rem,4vw,1.9rem);font-weight:680;line-height:1.15}
    .value,.power-reading,.counter{font-variant-numeric:tabular-nums}
    .unit{color:var(--muted);font-size:.84rem;margin-inline-start:5px;font-weight:500;white-space:nowrap}
    .water{color:var(--blue)}.flue{color:var(--amber)}
    .tile .coverage{margin-top:9px;color:var(--muted);font-size:.8rem;font-weight:500;line-height:1.35}
    .pellet-level{margin-top:12px;padding:12px 18px;display:grid;grid-template-columns:1fr minmax(0,1.4fr) auto;align-items:center;gap:14px}
    .pellet-level progress{margin:0}
    #pelletLevel{grid-column:3;text-align:right}
    .alarm-summary{display:flex;align-items:center;gap:10px;margin-top:12px;padding:12px 18px;min-height:48px}
    .alarm-summary .mark{width:7px;height:7px;border-radius:50%;background:currentColor;flex:none}
    .alarm-summary[data-state="clear"]{color:var(--green)}
    .alarm-summary[data-state="active"]{color:var(--red);background:#302221;border-color:#80534d}
    .alarm-summary[data-state="unknown"]{color:var(--muted)}
    .system-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
    .system-grid .panel{padding:16px 18px}
    .system-grid h2{color:var(--ink);font-size:1rem;margin-bottom:10px}
    .details div{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1.4fr);gap:10px;padding:8px 0}
    .details div+div{border-top:1px solid var(--edge)}
    .details dt,.details dd{font-size:.9rem;overflow-wrap:anywhere}
    .details dt{color:var(--muted)}.details dd{text-align:right}
    #clockStatus[data-verified="true"]{color:var(--green)}
    .lon-actions,.restart-actions{margin-top:12px;padding-top:12px;border-top:1px solid var(--edge)}
    .lon-actions button,.restart-actions button{border:1px solid var(--edge);border-radius:8px;padding:7px 12px;
      background:var(--raised);color:var(--ink);cursor:pointer}
    .lon-actions button:disabled{opacity:.55;cursor:default}
    #lonScanStatus,#lonNodeList{color:var(--muted);font-size:.85rem}
    #lonScanStatus{margin-top:8px}#lonNodeList{margin:8px 0 0;padding-left:20px}
    #history{padding:0;margin:0;list-style:none}
    #history li{display:flex;justify-content:space-between;align-items:baseline;gap:12px;
      padding:13px 15px;border-bottom:1px solid var(--edge)}
    #history li:last-child{border-bottom:0}
    #history strong{font-weight:620;overflow-wrap:anywhere}
    #history small{color:var(--muted);white-space:nowrap;font-variant-numeric:tabular-nums}
    #history .ongoing{color:var(--red)}
    .empty{padding:16px;color:var(--muted)}
    .parameter-list{padding:0 16px 3px}
    .parameter-list div{display:grid;grid-template-columns:minmax(0,2fr) minmax(0,1fr);
      gap:10px;padding:8px 0;border-top:1px solid var(--edge);font-size:.9rem;overflow-wrap:anywhere}
    .parameter-list dd{text-align:right;font-variant-numeric:tabular-nums}
    .parameter-list small{display:inline-block;color:var(--muted);font:inherit;font-size:.75rem;
      margin-inline-end:6px;min-width:2.1em}
    .offline .tile .value,.offline .power-reading,.offline .state{color:var(--muted)}
    @media(max-width:720px){.tiles{grid-template-columns:repeat(2,minmax(0,1fr))}}
    @media(max-width:550px){.wrap{width:calc(100% - 28px)}.mast{padding-block:16px;flex-wrap:wrap;gap:9px}
      nav{gap:2px;flex-wrap:wrap}nav button{padding:9px;font-size:.9rem}
      main{padding-top:17px}.power{padding:14px 16px}.tile{padding:13px}
      .system-grid{grid-template-columns:1fr}#history li{display:grid;gap:3px}}
  </style>
</head>
<body>
  <header>
    <div class="wrap">
      <div class="mast">
        <h1>BioWIN Exklusiv</h1>
        <div class="links">
          <span class="indicator" id="wifi" aria-label="Wi-Fi-status">Wi-Fi —</span>
          <span class="indicator" id="lon" aria-label="LON-status">LON —</span>
          <time id="time" aria-label="Lokal tid">—</time>
        </div>
      </div>
      <nav aria-label="Visning">
        <button type="button" data-page="overview" aria-controls="overview" aria-pressed="true">Översikt</button>
        <button type="button" data-page="alarms" aria-controls="alarms" aria-pressed="false">Larmlogg</button>
        <button type="button" data-page="parameters" aria-controls="parameters" aria-pressed="false">Parametrar</button>
        <button type="button" data-page="system" aria-controls="system" aria-pressed="false">System</button>
      </nav>
    </div>
  </header>
  <main class="wrap" id="main">
    <p class="connection" id="connection" role="status">Ansluter till Core2 …</p>
    <section id="overview" aria-label="Översikt">
      <div class="power panel">
        <div class="power-heading">
          <div><h2>Aktuell effekt</h2><p class="state" id="state">Status okänd</p></div>
          <span class="power-reading" id="power">—</span>
        </div>
        <progress id="powerMeter" value="0" max="100" aria-label="Aktuell effekt i procent"></progress>
      </div>
      <dl class="tiles">
        <div class="tile panel"><dt>Panntemperatur</dt><dd class="water"><span class="value" id="water">—</span><span class="unit">°C</span></dd></div>
        <div class="tile panel"><dt>Rökgastemperatur</dt><dd class="flue"><span class="value" id="flue">—</span><span class="unit">°C</span></dd></div>
        <div class="tile panel"><dt>Pellets senaste 24 h</dt><dd><span class="value" id="pellets">—</span><span class="unit">kg</span></dd><dd class="coverage" id="coverage">Beräknat · Datatäckning —</dd></div>
        <div class="tile panel"><dt>Pelletsmatning</dt><dd><span class="value" id="feed">—</span><span class="unit">kg/h</span></dd></div>
      </dl>
      <div class="pellet-level panel">
        <h2>Pelletsnivå</h2>
        <progress id="pelletLevelMeter" value="0" max="100" aria-label="Pelletsnivå i procent" hidden></progress>
        <span class="value" id="pelletLevel">—</span>
      </div>
      <div class="alarm-summary panel" id="alarmSummary" data-state="unknown"><span class="mark" aria-hidden="true"></span><p id="alarmText">Larmstatus okänd</p></div>
    </section>
    <section id="alarms" aria-label="Larmlogg" hidden>
      <div class="panel">
        <p id="historyStatus" class="empty">Hämtar larmloggen …</p>
        <ol id="history"></ol>
      </div>
    </section>
    <section id="parameters" aria-label="Parametrar" hidden>
      <div class="panel">
        <p id="parameterStatus" class="empty">Hämtar pannans parametrar …</p>
        <dl id="parameterList" class="parameter-list"></dl>
      </div>
    </section>
    <section id="system" aria-label="System" class="system-grid" hidden>
      <div class="panel">
        <h2>LON</h2>
        <dl class="details">
          <div><dt>Sändning</dt><dd id="txStatus">—</dd></div>
          <div><dt>Giltiga telegram</dt><dd class="counter" id="goodFrames">—</dd></div>
          <div><dt>CRC-fel</dt><dd class="counter" id="badFrames">—</dd></div>
          <div><dt>Sända telegram</dt><dd class="counter" id="sentFrames">—</dd></div>
        </dl>
        <div class="lon-actions">
          <button type="button" id="lonScan" disabled>Sök LON-moduler</button>
          <p id="lonScanStatus" role="status">Hämtar LON-noder …</p>
          <ul id="lonNodeList" aria-label="Upptäckta LON-noder" hidden></ul>
        </div>
      </div>
      <div class="panel">
        <h2>Klocka</h2>
        <dl class="details">
          <div><dt>Nätverkstid</dt><dd id="ntp">—</dd></div>
          <div><dt>Pannans tid</dt><dd class="counter" id="boilerTime">—</dd></div>
          <div><dt>Synkstatus</dt><dd id="clockStatus">—</dd></div>
        </dl>
      </div>
      <div class="panel">
        <h2>Core2</h2>
        <dl class="details">
          <div><dt>Wi-Fi-nätverk</dt><dd id="ssid">—</dd></div>
          <div><dt>IP-adress</dt><dd class="counter" id="ipAddress">—</dd></div>
          <div><dt>Lagring</dt><dd id="storage">—</dd></div>
          <div><dt>Programversion</dt><dd id="version">—</dd></div>
          <div><dt>Byggdatum</dt><dd id="buildDate">—</dd></div>
        </dl>
        <form id="restartForm" class="restart-actions" method="post" action="/api/restart">
          <button type="submit">Starta om M5</button>
        </form>
      </div>
    </section>
  </main>
  <script>
    'use strict';
    const element = id => document.getElementById(id);
    const set = (id, value) => { element(id).textContent = value; };
    const decimal = new Intl.NumberFormat('sv-SE', {minimumFractionDigits: 1, maximumFractionDigits: 1});
    const integer = new Intl.NumberFormat('sv-SE', {maximumFractionDigits: 0});
    const number = (value, formatter = decimal) => Number.isFinite(value) ? formatter.format(value) : '—';
    let activePage = 'overview';
    let alarmRequest = false;
    let parameterRequest = false;
    let lonRequest = false;
    let scanStarting = false;
    const parameterRows = new Map();

    element('restartForm').addEventListener('submit', event => {
      if (!window.confirm('Starta om M5? Webbanslutningen bryts en kort stund.')) event.preventDefault();
    });

    for (const button of document.querySelectorAll('nav button')) {
      button.addEventListener('click', () => {
        activePage = button.dataset.page;
        for (const control of document.querySelectorAll('nav button')) {
          const selected = control === button;
          control.setAttribute('aria-pressed', String(selected));
          element(control.dataset.page).hidden = !selected;
        }
        if (activePage === 'alarms') updateAlarms();
        if (activePage === 'parameters') updateParameters();
        if (activePage === 'system') updateLon();
      });
    }

    async function readJson(path, options = {}) {
      const controller = new AbortController();
      const timer = setTimeout(() => controller.abort(), 4000);
      try {
        const response = await fetch(path, {...options, cache: 'no-store', signal: controller.signal});
        if (!response.ok) throw new Error('HTTP ' + response.status);
        return await response.json();
      } finally {
        clearTimeout(timer);
      }
    }

    async function updateLon() {
      if (lonRequest || scanStarting) return;
      lonRequest = true;
      try {
        const status = await readJson('/api/lon/nodes');
        if (scanStarting) return;
        const progress = `Adress ${status.scannedThrough} av 127`;
        set('lonScanStatus', status.scanning
          ? (status.canScan ? `Söker … ${progress}` : `Sökningen väntar på LON · ${progress}`)
          : status.complete ? 'Sökningen är klar' : 'Lyssnar efter LON-noder');
        element('lonScan').disabled = status.scanning || !status.canScan;
        const list = element('lonNodeList');
        const rows = status.nodes.map(node => {
          const item = document.createElement('li');
          item.textContent = `Nod ${node.nodeId} · ${node.name} · ${node.frames} telegram`;
          return item;
        });
        list.replaceChildren(...rows);
        list.hidden = !rows.length;
      } catch {
        if (!scanStarting) {
          set('lonScanStatus', 'Kunde inte hämta LON-noder');
          element('lonScan').disabled = true;
        }
      } finally {
        lonRequest = false;
      }
    }

    element('lonScan').addEventListener('click', async () => {
      scanStarting = true;
      element('lonScan').disabled = true;
      try {
        await readJson('/api/lon/scan', {method: 'POST', headers: {'X-BioWIN-Scan': '1'}});
        set('lonScanStatus', 'Sökningen har startat');
      } catch {
        set('lonScanStatus', 'Kunde inte starta LON-sökningen');
      } finally {
        scanStarting = false;
      }
    });

    function connectionIndicator(id, name, up) {
      element(id).dataset.up = String(up);
      set(id, name + (up ? ' OK' : ' —'));
    }

    function showStatus(status) {
      connectionIndicator('wifi', 'Wi-Fi', status.wifi);
      connectionIndicator('lon', 'LON', status.lon);
      set('time', status.time || '—');
      set('state', status.state || 'Status okänd');
      set('power', Number.isFinite(status.power) ? number(status.power, integer) + ' %' : '—');
      element('powerMeter').value = status.power ?? 0;
      for (const field of ['water', 'flue', 'pellets', 'feed']) set(field, number(status[field]));
      set('coverage', 'Beräknat · Datatäckning ' + number(status.coverage, integer) + ' %');
      const levelAvailable = Number.isFinite(status.pelletHeightCm) && Number.isFinite(status.pelletLevelPercent);
      const levelMeter = element('pelletLevelMeter');
      levelMeter.hidden = !levelAvailable;
      levelMeter.value = levelAvailable ? status.pelletLevelPercent : 0;
      set('pelletLevel', levelAvailable ? `${number(status.pelletHeightCm, integer)} cm (${number(status.pelletLevelPercent, integer)} %)` : '—');
      const alarm = status.alarm;
      element('alarmSummary').dataset.state = alarm < 0 ? 'unknown' : alarm > 0 ? 'active' : 'clear';
      set('alarmText', alarm < 0 ? 'Larmstatus okänd' : alarm === 0 ? 'Inga aktiva larm' : status.alarmText);
      set('ntp', status.ntp ? 'Tid giltig' : 'Väntar på tid');
      set('storage', status.storageStatus ? status.storageStatus.replace(/^Lagring:? /, '') :
        (status.storage ? 'OK' : 'Ej tillgänglig'));
      for (const field of ['ssid', 'ipAddress', 'boilerTime', 'txStatus', 'version', 'buildDate']) {
        set(field, status[field] || '—');
      }
      set('clockStatus', status.clockStatus.replace(/^Klocka: /, ''));
      for (const field of ['goodFrames', 'badFrames', 'sentFrames']) set(field, number(status[field], integer));
      element('clockStatus').dataset.verified = String(status.clockVerified);
    }

    async function updateAlarms() {
      if (alarmRequest) return;
      alarmRequest = true;
      const label = element('historyStatus');
      const history = element('history');
      try {
        const alarms = await readJson('/api/alarms');
        const content = document.createDocumentFragment();
        for (const alarm of alarms) {
          const item = document.createElement('li');
          const title = document.createElement('strong');
          title.textContent = alarm.text;
          const period = document.createElement('small');
          period.textContent = alarm.start + ' – ' + (alarm.end || 'aktivt');
          if (!alarm.end) period.className = 'ongoing';
          item.append(title, period);
          content.append(item);
        }
        history.replaceChildren(content);
        label.hidden = alarms.length > 0;
        label.textContent = 'Inga registrerade larm';
      } catch {
        label.hidden = false;
        label.textContent = history.children.length ? 'Visar senast hämtade larm' : 'Kunde inte hämta larmloggen';
      } finally {
        alarmRequest = false;
      }
    }

    async function updateParameters() {
      if (parameterRequest) return;
      parameterRequest = true;
      try {
        const parameters = await readJson('/api/parameters');
        let received = 0;
        for (const parameter of parameters) {
          let value = parameterRows.get(parameter.index);
          if (!value) {
            const row = document.createElement('div');
            const name = document.createElement('dt');
            const index = document.createElement('small');
            index.textContent = '0x' + parameter.index.toString(16).padStart(2, '0').toUpperCase();
            name.append(index, parameter.name);
            value = document.createElement('dd');
            row.append(name, value);
            element('parameterList').append(row);
            parameterRows.set(parameter.index, value);
          }
          if (parameter.value !== null) ++received;
          const text = parameter.value ?? '—';
          if (value.textContent !== text) value.textContent = text;
        }
        set('parameterStatus', received + ' av ' + parameters.length + ' värden mottagna');
      } catch {
        set('parameterStatus', parameterRows.size ? 'Visar senast hämtade värden' : 'Kunde inte hämta parametrarna');
      } finally {
        parameterRequest = false;
      }
    }

    async function refresh() {
      try {
        showStatus(await readJson('/api/status'));
        element('connection').hidden = true;
        element('main').classList.remove('offline');
      } catch {
        set('connection', 'Ingen webbkontakt. Visar senast hämtade värden.');
        element('connection').hidden = false;
        element('main').classList.add('offline');
        connectionIndicator('wifi', 'Wi-Fi', false);
        connectionIndicator('lon', 'LON', false);
      }
      if (activePage === 'alarms') await updateAlarms();
      if (activePage === 'parameters' && !document.hidden) await updateParameters();
      if (activePage === 'system' && !document.hidden) await updateLon();
      setTimeout(refresh, 2500);
    }
    refresh();
  </script>
</body>
</html>)BIOWIN";

static constexpr char restartPage[] = R"BIOWIN(<!doctype html>
<html lang="sv">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="refresh" content="12; url=/">
<title>M5 startar om</title>
<body style="color-scheme:dark;background:#101619;color:#f1f5ef;font:16px system-ui;margin:2rem">
  <h1>M5 startar om</h1>
  <p><a href="/">Öppna översikten igen</a></p>
</body>
</html>)BIOWIN";
