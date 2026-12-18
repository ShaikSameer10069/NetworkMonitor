// Network Monitor - Enhanced Companion Dashboard
// Serves live host status with Real-time Search, Multi-Column Sorting,
// Status Filters, Branch / Grid / Flat Views, Modal Inspector, CSV Export,
// Dark/Light Theme Switching, and Audio Outage Alerts.

(function () {
  'use strict';

  const API_BASE = window.location.origin;
  const TOKEN_KEY = 'nm_token';
  const THEME_KEY = 'nm_theme';
  const VIEW_KEY = 'nm_view';
  const AUDIO_KEY = 'nm_audio';
  const INTERVAL_KEY = 'nm_interval';
  const SORT_KEY = 'nm_sort';
  const SORT_DIR_KEY = 'nm_sort_dir';

  // DOM Elements
  const hostContainerEl = document.getElementById('hostContainer');
  const setupOverlayEl = document.getElementById('setupOverlay');
  const tokenInputEl = document.getElementById('tokenInput');
  const setupErrorEl = document.getElementById('setupError');
  const cancelSetupBtnEl = document.getElementById('cancelSetupBtn');
  const bannerEl = document.getElementById('banner');
  const headerDotEl = document.getElementById('headerDot');
  const updatedTextEl = document.getElementById('updatedText');
  const nextRefreshTextEl = document.getElementById('nextRefreshText');

  const statAllEl = document.getElementById('statAll');
  const statUpEl = document.getElementById('statUp');
  const statDownEl = document.getElementById('statDown');
  const statUnknownEl = document.getElementById('statUnknown');
  const statCards = {
    ALL: document.getElementById('statCardAll'),
    UP: document.getElementById('statCardUp'),
    DOWN: document.getElementById('statCardDown'),
    UNKNOWN: document.getElementById('statCardUnknown'),
  };

  const searchInputEl = document.getElementById('searchInput');
  const clearSearchBtnEl = document.getElementById('clearSearchBtn');
  const sortSelectEl = document.getElementById('sortSelect');
  const btnSortOrderEl = document.getElementById('btnSortOrder');
  const sortOrderIconEl = document.getElementById('sortOrderIcon');
  const viewSelectEl = document.getElementById('viewSelect');
  const intervalSelectEl = document.getElementById('intervalSelect');
  const btnExportCsvEl = document.getElementById('btnExportCsv');
  const matchCountTextEl = document.getElementById('matchCountText');
  const accordionActionsEl = document.getElementById('accordionActions');
  const btnExpandAllEl = document.getElementById('btnExpandAll');
  const btnCollapseAllEl = document.getElementById('btnCollapseAll');

  const btnThemeEl = document.getElementById('btnTheme');
  const btnAudioEl = document.getElementById('btnAudio');
  const btnRefreshEl = document.getElementById('btnRefresh');
  const settingsBtnEl = document.getElementById('settingsBtn');
  const connectBtnEl = document.getElementById('connectBtn');

  // Modal Elements
  const hostModalBackdropEl = document.getElementById('hostModalBackdrop');
  const modalCloseBtnEl = document.getElementById('modalCloseBtn');
  const modalHostTitleEl = document.getElementById('modalHostTitle');
  const modalTargetEl = document.getElementById('modalTarget');
  const modalStatusEl = document.getElementById('modalStatus');
  const modalLatencyEl = document.getElementById('modalLatency');
  const modalTypeEl = document.getElementById('modalType');
  const modalBranchEl = document.getElementById('modalBranch');
  const modalUptimeEl = document.getElementById('modalUptime');
  const modalLastChangeEl = document.getElementById('modalLastChange');
  const btnCopyIpEl = document.getElementById('btnCopyIp');
  const btnOpenWebEl = document.getElementById('btnOpenWeb');

  // State
  let currentToken = null;
  let rawHosts = [];
  let previousHostStates = new Map();
  let pollIntervalMs = 15000;
  let pollTimer = null;
  let countdownTimer = null;
  let secondsUntilRefresh = 15;
  let currentFilter = 'ALL';
  let searchQuery = '';
  let currentSort = 'name';
  let sortAscending = true;
  let currentView = 'branch';
  let currentTheme = 'auto'; // 'auto' | 'dark' | 'light'
  let audioAlertsEnabled = false;
  let selectedHostForModal = null;

  // ---- Helper Functions ------------------------------------------------

  function escapeHtml(value) {
    if (value === undefined || value === null) return '';
    return String(value)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&#39;');
  }

  function statusClass(status) {
    if (status === 'UP') return 'up';
    if (status === 'DOWN') return 'down';
    return 'unknown';
  }

  function statusLabel(status) {
    if (status === 'UP') return 'Active';
    if (status === 'DOWN') return 'Inactive';
    return 'Unknown';
  }

  function parseIpToNumber(ip) {
    if (!ip) return 0;
    const parts = ip.split('.').map(Number);
    if (parts.length === 4 && parts.every(p => !isNaN(p))) {
      return (parts[0] << 24) + (parts[1] << 16) + (parts[2] << 8) + parts[3];
    }
    return 0;
  }

  function parseResponseTime(rt) {
    if (!rt || rt === '--') return 999999;
    const match = rt.match(/([\d.]+)/);
    return match ? parseFloat(match[1]) : 999999;
  }

  function parseUptime(up) {
    if (!up || up === '--') return -1;
    const match = up.match(/([\d.]+)/);
    return match ? parseFloat(match[1]) : -1;
  }

  // ---- Web Audio API Synthesizer (Beep Alert for Outages) -------------

  function playOutageAlertSound() {
    if (!audioAlertsEnabled) return;
    try {
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return;
      const ctx = new AudioCtx();

      const osc1 = ctx.createOscillator();
      const gain1 = ctx.createGain();
      osc1.type = 'sawtooth';
      osc1.frequency.setValueAtTime(440, ctx.currentTime);
      osc1.frequency.setValueAtTime(330, ctx.currentTime + 0.12);

      gain1.gain.setValueAtTime(0.3, ctx.currentTime);
      gain1.gain.exponentialRampToValueAtTime(0.01, ctx.currentTime + 0.35);

      osc1.connect(gain1);
      gain1.connect(ctx.destination);
      osc1.start();
      osc1.stop(ctx.currentTime + 0.35);
    } catch (e) {
      /* Audio context blocked by browser autoplay policy until user gesture */
    }
  }

  // ---- Storage Management ---------------------------------------------

  function getStored(key, def) {
    try {
      const val = localStorage.getItem(key);
      return val !== null ? val : def;
    } catch (e) { return def; }
  }

  function setStored(key, val) {
    try { localStorage.setItem(key, val); } catch (e) {}
  }

  function clearStored(key) {
    try { localStorage.removeItem(key); } catch (e) {}
  }

  // ---- Theme Management -----------------------------------------------

  function applyTheme(theme) {
    currentTheme = theme;
    setStored(THEME_KEY, theme);

    if (theme === 'dark') {
      document.documentElement.setAttribute('data-theme', 'dark');
      btnThemeEl.innerHTML = '&#9788;';
      btnThemeEl.title = 'Theme: Dark (click for Light)';
      setThemeColor('#111827');
    } else if (theme === 'light') {
      document.documentElement.setAttribute('data-theme', 'light');
      btnThemeEl.innerHTML = '&#9790;';
      btnThemeEl.title = 'Theme: Light (click for Auto)';
      setThemeColor('#2563eb');
    } else {
      document.documentElement.removeAttribute('data-theme');
      btnThemeEl.innerHTML = '&#9680;';
      btnThemeEl.title = 'Theme: Auto System (click for Dark)';
      const isDark = window.matchMedia('(prefers-color-scheme: dark)').matches;
      setThemeColor(isDark ? '#111827' : '#2563eb');
    }
  }

  function setThemeColor(hex) {
    const meta = document.querySelector('meta[name="theme-color"]');
    if (meta) meta.setAttribute('content', hex);
  }

  function cycleTheme() {
    if (currentTheme === 'auto') applyTheme('dark');
    else if (currentTheme === 'dark') applyTheme('light');
    else applyTheme('auto');
  }

  // ---- Audio Alert Management -----------------------------------------

  function updateAudioButton() {
    btnAudioEl.innerHTML = audioAlertsEnabled ? '&#128266;' : '&#128263;';
    btnAudioEl.title = audioAlertsEnabled ? 'Outage Sound Alerts: ON (click to mute)' : 'Outage Sound Alerts: OFF (click to enable)';
    btnAudioEl.classList.toggle('active', audioAlertsEnabled);
  }

  function toggleAudio() {
    audioAlertsEnabled = !audioAlertsEnabled;
    setStored(AUDIO_KEY, audioAlertsEnabled ? '1' : '0');
    updateAudioButton();
    if (audioAlertsEnabled) playOutageAlertSound();
  }

  // ---- Setup Overlay --------------------------------------------------

  function showSetup(prefill, errorMsg) {
    tokenInputEl.value = prefill || '';
    if (errorMsg) {
      setupErrorEl.textContent = errorMsg;
      setupErrorEl.classList.add('show');
    } else {
      setupErrorEl.classList.remove('show');
    }
    cancelSetupBtnEl.style.display = currentToken ? 'block' : 'none';
    setupOverlayEl.classList.add('show');
    setTimeout(() => tokenInputEl.focus(), 100);
  }

  function hideSetup() {
    setupOverlayEl.classList.remove('show');
  }

  // ---- Banner (Outage & Error Alerts) ---------------------------------

  function showBanner(kind, msg) {
    bannerEl.className = 'banner show ' + kind;
    bannerEl.innerHTML = msg;
  }

  function hideBanner() {
    bannerEl.classList.remove('show');
  }

  // ---- Filter & Sort Logic --------------------------------------------

  function setFilter(filter) {
    currentFilter = filter;
    document.querySelectorAll('.filterPill').forEach((btn) => {
      btn.classList.toggle('active', btn.dataset.filter === filter);
    });
    Object.keys(statCards).forEach((k) => {
      if (statCards[k]) statCards[k].classList.toggle('selected', k === filter);
    });
    render();
  }

  function filterAndSortHosts(hosts) {
    let list = hosts.slice();

    // 1. Status Filter
    if (currentFilter !== 'ALL') {
      list = list.filter((h) => {
        const c = statusClass(h.status);
        if (currentFilter === 'UP') return c === 'up';
        if (currentFilter === 'DOWN') return c === 'down';
        if (currentFilter === 'UNKNOWN') return c === 'unknown';
        return true;
      });
    }

    // 2. Search Query Filter
    if (searchQuery) {
      const q = searchQuery.toLowerCase();
      list = list.filter((h) => {
        const name = (h.name || '').toLowerCase();
        const target = (h.target || '').toLowerCase();
        const branch = (h.branch || '').toLowerCase();
        const group = (h.group || '').toLowerCase();
        const type = (h.type || '').toLowerCase();
        const status = (h.status || '').toLowerCase();
        const responseTime = (h.responseTime || '').toLowerCase();
        return name.includes(q) || target.includes(q) || branch.includes(q) ||
               group.includes(q) || type.includes(q) || status.includes(q) ||
               responseTime.includes(q);
      });
    }

    // 3. Multi-Column Sorting
    list.sort((a, b) => {
      let cmp = 0;
      switch (currentSort) {
        case 'target': {
          const ipA = parseIpToNumber(a.target);
          const ipB = parseIpToNumber(b.target);
          cmp = (ipA && ipB) ? (ipA - ipB) : String(a.target).localeCompare(String(b.target), undefined, { numeric: true });
          break;
        }
        case 'status': {
          const score = (s) => (s === 'DOWN' ? 0 : s === 'UP' ? 1 : 2);
          cmp = score(a.status) - score(b.status);
          if (cmp === 0) cmp = String(a.name).localeCompare(String(b.name));
          break;
        }
        case 'responseTime': {
          cmp = parseResponseTime(a.responseTime) - parseResponseTime(b.responseTime);
          break;
        }
        case 'uptime': {
          cmp = parseUptime(b.uptime) - parseUptime(a.uptime); // Default high-to-low
          break;
        }
        case 'branch': {
          cmp = String(a.branch || 'Other').localeCompare(String(b.branch || 'Other'));
          if (cmp === 0) cmp = String(a.name).localeCompare(String(b.name));
          break;
        }
        case 'name':
        default:
          cmp = String(a.name).localeCompare(String(b.name), undefined, { numeric: true });
          break;
      }
      return sortAscending ? cmp : -cmp;
    });

    return list;
  }

  function groupByBranch(hosts) {
    const map = new Map();
    for (const h of hosts) {
      const b = (h.branch && String(h.branch).trim()) || 'Other';
      if (!map.has(b)) map.set(b, []);
      map.get(b).push(h);
    }
    const names = Array.from(map.keys()).sort((a, b) => a.localeCompare(b));
    return names.map((name) => ({ name: name, hosts: map.get(name) }));
  }

  // ---- Rendering ------------------------------------------------------

  function render() {
    let upCount = 0, downCount = 0, unknownCount = 0;
    for (const h of rawHosts) {
      const c = statusClass(h.status);
      if (c === 'up') upCount++;
      else if (c === 'down') downCount++;
      else unknownCount++;
    }

    statAllEl.textContent = String(rawHosts.length);
    statUpEl.textContent = String(upCount);
    statDownEl.textContent = String(downCount);
    statUnknownEl.textContent = String(unknownCount);

    headerDotEl.classList.remove('ok', 'bad');
    headerDotEl.classList.add(downCount > 0 ? 'bad' : 'ok');

    const filtered = filterAndSortHosts(rawHosts);

    // Match count text
    if (searchQuery || currentFilter !== 'ALL') {
      matchCountTextEl.textContent = `Showing ${filtered.length} of ${rawHosts.length} devices`;
    } else {
      matchCountTextEl.textContent = `${rawHosts.length} devices monitored`;
    }

    accordionActionsEl.style.display = (currentView === 'branch' && filtered.length > 0) ? 'inline-flex' : 'none';

    hostContainerEl.innerHTML = '';

    if (filtered.length === 0) {
      if (rawHosts.length === 0) {
        hostContainerEl.innerHTML = '<div class="emptyState">&#128268; No hosts configured in NetworkMonitor yet.</div>';
      } else {
        hostContainerEl.innerHTML = `
          <div class="emptyState">
            &#128269; No equipment matches the current filter/search.
            <div style="margin-top:10px;">
              <button class="smallBtn" id="btnResetFilters">Clear Search & Filters</button>
            </div>
          </div>`;
        document.getElementById('btnResetFilters')?.addEventListener('click', () => {
          searchInputEl.value = '';
          searchQuery = '';
          clearSearchBtnEl.classList.remove('show');
          setFilter('ALL');
        });
      }
      return;
    }

    if (currentView === 'branch') {
      renderBranchView(filtered);
    } else if (currentView === 'grid') {
      renderGridView(filtered);
    } else {
      renderTableView(filtered);
    }
  }

  function renderBranchView(hosts) {
    const openBranches = new Set();
    hostContainerEl.querySelectorAll('.branch[open]').forEach((el) => {
      openBranches.add(el.dataset.branch);
    });
    const isFirst = !hostContainerEl.dataset.rendered;

    const groups = groupByBranch(hosts);

    for (const group of groups) {
      let gUp = 0, gDown = 0;
      for (const h of group.hosts) {
        const c = statusClass(h.status);
        if (c === 'up') gUp++;
        else if (c === 'down') gDown++;
      }
      const gUnknown = group.hosts.length - gUp - gDown;

      const details = document.createElement('details');
      details.className = 'branch' + (gDown > 0 ? ' hasOutage' : '');
      details.dataset.branch = group.name;
      if (isFirst || openBranches.has(group.name) || gDown > 0) details.open = true;

      const summary = document.createElement('summary');
      summary.innerHTML = `
        <span class="left">
          <span class="chev">&#9656;</span>
          <span class="bName">${escapeHtml(group.name)}</span>
        </span>
        <span class="counts">
          ${gUp ? `<span class="badge up">${gUp} up</span>` : ''}
          ${gDown ? `<span class="badge down">${gDown} down</span>` : ''}
          ${gUnknown ? `<span class="badge unknown">${gUnknown}</span>` : ''}
        </span>
      `;
      details.appendChild(summary);

      for (const h of group.hosts) {
        details.appendChild(createHostRowElement(h));
      }

      hostContainerEl.appendChild(details);
    }
    hostContainerEl.dataset.rendered = '1';
  }

  function renderTableView(hosts) {
    const wrapper = document.createElement('div');
    wrapper.className = 'branch';
    for (const h of hosts) {
      wrapper.appendChild(createHostRowElement(h, true));
    }
    hostContainerEl.appendChild(wrapper);
  }

  function createHostRowElement(h, showBranch = false) {
    const cls = statusClass(h.status);
    const row = document.createElement('div');
    row.className = 'hostRow';
    row.innerHTML = `
      <span class="dot ${cls}"></span>
      <span class="mainInfo">
        <div class="name">
          ${escapeHtml(h.name)}
          ${h.type ? `<span style="font-size:10px; font-weight:500; color:var(--text-muted); background:var(--bg); border:1px solid var(--border); padding:1px 5px; border-radius:4px;">${escapeHtml(h.type)}</span>` : ''}
        </div>
        <div class="sub">
          ${escapeHtml(h.target)}
          ${showBranch && h.branch ? ` &bull; ${escapeHtml(h.branch)}` : ''}
        </div>
      </span>
      <span class="metaInfo">
        <span class="statusBadge ${cls}">${statusLabel(h.status)}</span>
        ${h.responseTime && h.responseTime !== '--' ? `<span class="latency">&#9889; ${escapeHtml(h.responseTime)}</span>` : ''}
        ${h.uptime && h.uptime !== '--' ? `<span style="font-size:10px; color:var(--text-muted);">${escapeHtml(h.uptime)}</span>` : ''}
      </span>
    `;
    row.addEventListener('click', () => openHostModal(h));
    return row;
  }

  function renderGridView(hosts) {
    const grid = document.createElement('div');
    grid.className = 'gridContainer';

    for (const h of hosts) {
      const cls = statusClass(h.status);
      const card = document.createElement('div');
      card.className = `gridCard ${cls}`;
      card.innerHTML = `
        <div class="top">
          <div>
            <div class="cName">${escapeHtml(h.name)}</div>
            <div class="cTarget">${escapeHtml(h.target)}</div>
          </div>
          <span class="statusBadge ${cls}" style="font-size:10.5px; padding:2px 6px; border-radius:6px; font-weight:700;">${statusLabel(h.status)}</span>
        </div>
        <div class="cBranch">&#128193; ${escapeHtml(h.branch || 'Other')}</div>
        <div class="cBottom">
          <span>${h.responseTime && h.responseTime !== '--' ? `&#9889; ${escapeHtml(h.responseTime)}` : (h.type || 'ICMP')}</span>
          <span style="font-weight:600;">${escapeHtml(h.uptime || '--')}</span>
        </div>
      `;
      card.addEventListener('click', () => openHostModal(h));
      grid.appendChild(card);
    }
    hostContainerEl.appendChild(grid);
  }

  // ---- Host Detail Modal ----------------------------------------------

  function openHostModal(h) {
    selectedHostForModal = h;
    modalHostTitleEl.textContent = h.name || 'Equipment Details';
    modalTargetEl.textContent = h.target || '--';
    modalStatusEl.innerHTML = `<span class="statusBadge ${statusClass(h.status)}">${statusLabel(h.status)}</span>`;
    modalLatencyEl.textContent = h.responseTime || '--';
    modalTypeEl.textContent = h.type || 'ICMP Ping';
    modalBranchEl.textContent = h.branch || 'Other';
    modalUptimeEl.textContent = h.uptime || '--';
    modalLastChangeEl.textContent = h.lastChange || '--';

    btnCopyIpEl.textContent = 'Copy IP';
    hostModalBackdropEl.classList.add('show');
  }

  function closeHostModal() {
    hostModalBackdropEl.classList.remove('show');
    selectedHostForModal = null;
  }

  // ---- CSV Export -----------------------------------------------------

  function exportToCsv() {
    const list = filterAndSortHosts(rawHosts);
    if (list.length === 0) return;

    const headers = ['Name', 'Target', 'Branch', 'Group', 'Type', 'Status', 'ResponseTime', 'Uptime', 'LastChange'];
    const csvRows = [headers.join(',')];

    for (const h of list) {
      const row = [
        `"${(h.name || '').replace(/"/g, '""')}"`,
        `"${(h.target || '').replace(/"/g, '""')}"`,
        `"${(h.branch || '').replace(/"/g, '""')}"`,
        `"${(h.group || '').replace(/"/g, '""')}"`,
        `"${(h.type || '').replace(/"/g, '""')}"`,
        `"${(h.status || '').replace(/"/g, '""')}"`,
        `"${(h.responseTime || '').replace(/"/g, '""')}"`,
        `"${(h.uptime || '').replace(/"/g, '""')}"`,
        `"${(h.lastChange || '').replace(/"/g, '""')}"`,
      ];
      csvRows.push(row.join(','));
    }

    const blob = new Blob([csvRows.join('\r\n')], { type: 'text/csv;charset=utf-8;' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    const timestamp = new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-');
    link.setAttribute('href', url);
    link.setAttribute('download', `NetworkMonitor_Fleet_${timestamp}.csv`);
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);
  }

  // ---- Networking & Polling -------------------------------------------

  async function fetchStatus(isManual = false) {
    if (!currentToken) return;

    if (isManual) {
      btnRefreshEl.classList.add('spinning');
    }

    try {
      const res = await fetch(
        API_BASE + '/api/status?token=' + encodeURIComponent(currentToken),
        { cache: 'no-store' }
      );

      if (res.status === 401) {
        clearStored(TOKEN_KEY);
        currentToken = null;
        stopPolling();
        showSetup('', 'Access token was not accepted. Please re-enter.');
        return;
      }

      if (!res.ok) {
        showBanner('error', 'NetworkMonitor returned an unexpected error. Retrying...');
        return;
      }

      const data = await res.json();
      hideBanner();

      const newHosts = Array.isArray(data.hosts) ? data.hosts : [];

      // Check for state changes & trigger audio alerts if new outage occurred
      let newlyDown = 0;
      for (const h of newHosts) {
        const prev = previousHostStates.get(h.target);
        if (prev === 'UP' && h.status === 'DOWN') {
          newlyDown++;
        }
        previousHostStates.set(h.target, h.status);
      }

      if (newlyDown > 0 && previousHostStates.size > 0) {
        playOutageAlertSound();
      }

      rawHosts = newHosts;
      updatedTextEl.textContent = 'Updated ' + new Date().toLocaleTimeString();
      secondsUntilRefresh = Math.round(pollIntervalMs / 1000);
      render();
    } catch (err) {
      showBanner(
        'error',
        "&#9888; Cannot reach NetworkMonitor. Verify the desktop app is running and your device is on the same network."
      );
    } finally {
      if (isManual) {
        setTimeout(() => btnRefreshEl.classList.remove('spinning'), 500);
      }
    }
  }

  function startPolling() {
    fetchStatus();
    stopPolling();

    if (pollIntervalMs > 0) {
      secondsUntilRefresh = Math.round(pollIntervalMs / 1000);
      nextRefreshTextEl.textContent = `Auto: ${secondsUntilRefresh}s`;

      countdownTimer = setInterval(() => {
        secondsUntilRefresh--;
        if (secondsUntilRefresh <= 0) {
          secondsUntilRefresh = Math.round(pollIntervalMs / 1000);
        }
        nextRefreshTextEl.textContent = `Auto: ${secondsUntilRefresh}s`;
      }, 1000);

      pollTimer = setInterval(fetchStatus, pollIntervalMs);
    } else {
      nextRefreshTextEl.textContent = 'Auto: Paused';
    }
  }

  function stopPolling() {
    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    if (countdownTimer) { clearInterval(countdownTimer); countdownTimer = null; }
  }

  // ---- Event Listeners & Wiring ---------------------------------------

  function wireEvents() {
    // Search input
    searchInputEl.addEventListener('input', (e) => {
      searchQuery = e.target.value.trim();
      clearSearchBtnEl.classList.toggle('show', searchQuery.length > 0);
      render();
    });

    clearSearchBtnEl.addEventListener('click', () => {
      searchInputEl.value = '';
      searchQuery = '';
      clearSearchBtnEl.classList.remove('show');
      searchInputEl.focus();
      render();
    });

    // Keyboard shortcut '/' to search
    document.addEventListener('keydown', (e) => {
      if (e.key === '/' && document.activeElement !== searchInputEl && document.activeElement !== tokenInputEl) {
        e.preventDefault();
        searchInputEl.focus();
      }
      if (e.key === 'Escape') {
        if (hostModalBackdropEl.classList.contains('show')) closeHostModal();
        if (setupOverlayEl.classList.contains('show') && currentToken) hideSetup();
      }
    });

    // Filter pills
    document.querySelectorAll('.filterPill').forEach((btn) => {
      btn.addEventListener('click', () => setFilter(btn.dataset.filter));
    });

    // Summary cards filter click
    Object.keys(statCards).forEach((key) => {
      statCards[key]?.addEventListener('click', () => setFilter(key));
    });

    // Sort select & order toggle
    sortSelectEl.value = currentSort;
    sortSelectEl.addEventListener('change', (e) => {
      currentSort = e.target.value;
      setStored(SORT_KEY, currentSort);
      render();
    });

    btnSortOrderEl.addEventListener('click', () => {
      sortAscending = !sortAscending;
      setStored(SORT_DIR_KEY, sortAscending ? 'asc' : 'desc');
      sortOrderIconEl.innerHTML = sortAscending ? '&#9650;' : '&#9660;';
      render();
    });

    // View selector
    viewSelectEl.value = currentView;
    viewSelectEl.addEventListener('change', (e) => {
      currentView = e.target.value;
      setStored(VIEW_KEY, currentView);
      render();
    });

    // Refresh interval selector
    intervalSelectEl.value = String(pollIntervalMs);
    intervalSelectEl.addEventListener('change', (e) => {
      pollIntervalMs = parseInt(e.target.value, 10);
      setStored(INTERVAL_KEY, String(pollIntervalMs));
      startPolling();
    });

    // Expand / Collapse all accordion
    btnExpandAllEl?.addEventListener('click', () => {
      hostContainerEl.querySelectorAll('.branch').forEach(d => d.open = true);
    });
    btnCollapseAllEl?.addEventListener('click', () => {
      hostContainerEl.querySelectorAll('.branch').forEach(d => d.open = false);
    });

    // CSV Export button
    btnExportCsvEl.addEventListener('click', exportToCsv);

    // Header buttons
    btnThemeEl.addEventListener('click', cycleTheme);
    btnAudioEl.addEventListener('click', toggleAudio);
    btnRefreshEl.addEventListener('click', () => fetchStatus(true));
    settingsBtnEl.addEventListener('click', () => showSetup(currentToken || '', null));

    // Connect token button
    connectBtnEl.addEventListener('click', () => {
      const val = tokenInputEl.value.trim();
      if (!val) return;
      setStored(TOKEN_KEY, val);
      currentToken = val;
      hideSetup();
      startPolling();
    });

    tokenInputEl.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') connectBtnEl.click();
    });

    cancelSetupBtnEl?.addEventListener('click', hideSetup);

    // Modal close & actions
    modalCloseBtnEl.addEventListener('click', closeHostModal);
    hostModalBackdropEl.addEventListener('click', (e) => {
      if (e.target === hostModalBackdropEl) closeHostModal();
    });

    btnCopyIpEl.addEventListener('click', () => {
      if (!selectedHostForModal) return;
      navigator.clipboard.writeText(selectedHostForModal.target).then(() => {
        btnCopyIpEl.textContent = 'Copied!';
        setTimeout(() => { btnCopyIpEl.textContent = 'Copy IP'; }, 1500);
      });
    });

    btnOpenWebEl.addEventListener('click', () => {
      if (!selectedHostForModal) return;
      let target = selectedHostForModal.target;
      if (!target.startsWith('http://') && !target.startsWith('https://')) {
        target = 'http://' + target;
      }
      window.open(target, '_blank');
    });

    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'visible' && currentToken) fetchStatus();
    });

    if ('serviceWorker' in navigator) {
      window.addEventListener('load', () => {
        navigator.serviceWorker.register('sw.js').catch(() => {});
      });
    }
  }

  // ---- Bootstrap ------------------------------------------------------

  function init() {
    // Restore preferences
    currentTheme = getStored(THEME_KEY, 'auto');
    applyTheme(currentTheme);

    currentView = getStored(VIEW_KEY, 'branch');
    currentSort = getStored(SORT_KEY, 'name');
    sortAscending = getStored(SORT_DIR_KEY, 'asc') === 'asc';
    sortOrderIconEl.innerHTML = sortAscending ? '&#9650;' : '&#9660;';

    audioAlertsEnabled = getStored(AUDIO_KEY, '0') === '1';
    updateAudioButton();

    pollIntervalMs = parseInt(getStored(INTERVAL_KEY, '15000'), 10);

    wireEvents();

    // Check URL token query
    const params = new URLSearchParams(window.location.search);
    const urlToken = params.get('token');

    if (urlToken) {
      setStored(TOKEN_KEY, urlToken);
      const cleanUrl = window.location.origin + window.location.pathname;
      window.history.replaceState({}, '', cleanUrl);
    }

    currentToken = getStored(TOKEN_KEY, null);

    if (!currentToken) {
      showSetup('', null);
      return;
    }

    startPolling();
  }

  document.addEventListener('DOMContentLoaded', init);
})();
