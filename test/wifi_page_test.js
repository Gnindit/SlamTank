// Exercise the inline setup-page renderer with connection and DHCP transitions.
const GLib = imports.gi.GLib;
const ByteArray = imports.byteArray;
const [ok, source] = GLib.file_get_contents('src/wifi_manager.cpp');
if (!ok) throw new Error('Cannot read WiFi settings page');
const match = ByteArray.toString(source).match(/<script>([\s\S]*?)<\/script>/);
if (!match) throw new Error('WiFi page script missing');
const script = match[1].replace('refresh();setInterval(refresh,3000);', '');
const nodes = {};
const documentStub = {
  getElementById(id) {
    return nodes[id] || (nodes[id] = {hidden:false,textContent:'',removeAttribute(key){delete this[key];}});
  }
};
const {renderConnection} = new Function('document', script + '\nreturn {renderConnection};')(documentStub);
const node = id => documentStub.getElementById(id);
const assert = (condition, message) => { if (!condition) throw new Error(message); };
const connected = {connected:true,applying:false,ip:'192.0.2.42',ssid:'New owner WiFi'};

for (const state of [
  {...connected,connected:false},
  {...connected,applying:true},
  {...connected,ip:'0.0.0.0'},
  {...connected,ip:''}
]) {
  renderConnection(state);
  assert(node('router-address').hidden, 'Address must stay hidden until the new connection has an IP');
  assert(!node('router-link').href, 'Waiting/disconnected state must not link to an old address');
}
renderConnection(connected);
assert(!node('router-address').hidden, 'Connected address panel missing');
assert(node('router-ip').textContent === connected.ip, 'Router IP not visible');
assert(node('router-ssid').textContent === connected.ssid, 'Target local WiFi name missing');
assert(node('router-link').href === 'http://192.0.2.42/', 'Dashboard link uses the wrong address');
renderConnection({...connected,connected:false});
assert(node('router-address').hidden && !node('router-link').href, 'Confirmed disconnect must clear the old address');
print('WiFi setup UI: DHCP wait, router IP, dashboard link and stale-address clearing: OK');
