'use strict';
(() => {
  const element = id => document.getElementById(id);
  if (!element('github-update')) return;
  let state = null, posting = false, actionError = '', stopped = false;
  async function request(url, options = {}) {
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 5000);
    try {
      const response = await fetch(url, {...options, credentials: 'same-origin', cache: 'no-store', signal: controller.signal});
      if (!response.ok) throw new Error(await response.text());
      return response;
    } finally { clearTimeout(timeout); }
  }
  function render() {
    element('github-current').textContent = state.current;
    element('github-latest').textContent = state.latest || 'Ingen kontrollerad release';
    element('github-check').disabled = posting || state.busy || state.restarting || !state.internetReady;
    element('github-install').disabled = posting || state.busy || state.restarting || !state.internetReady || !state.available;
    element('github-message').textContent = actionError || (state.internetReady || state.busy || state.restarting ? state.message : 'Väntar på routeranslutning och internettid.');
    const progress = element('github-progress');
    progress.hidden = !state.busy || !state.size || !state.received;
    progress.value = state.size ? Math.min(100, state.received * 100 / state.size) : 0;
    if (state.restarting) stopped = true;
  }
  async function poll() {
    if (stopped) return;
    try {
      state = await (await request('/api/github/status')).json();
      render();
    } catch (error) {
      element('github-message').textContent = 'Kunde inte nå SlamTank. Ladda om sidan när enheten är tillgänglig.';
      element('github-check').disabled = element('github-install').disabled = true;
    }
  }
  async function action(install) {
    if (!state || posting || state.busy || state.restarting) return;
    posting = true; actionError = ''; render();
    try {
      await request(install ? '/api/github/install' : '/api/github/check', {
        method: 'POST', body: new URLSearchParams({token: state.token, release: state.latest})
      });
    } catch (error) { actionError = error.message || 'Anropet misslyckades. Kontrollera status.'; }
    finally { posting = false; await poll(); }
  }
  element('github-check').addEventListener('click', () => action(false));
  element('github-install').addEventListener('click', () => action(true));
  poll(); setInterval(poll, 2000);
})();
