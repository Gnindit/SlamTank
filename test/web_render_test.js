// Run the production UI against a small DOM, without network or browser timers.
const GLib = imports.gi.GLib;
const ByteArray = imports.byteArray;
const [ok, bytes] = GLib.file_get_contents('data/app.js');
if (!ok) throw new Error('Cannot load UI');
function element() {
  return {
    textContent: '', hidden: false, style: {}, children: [], attributes: {},
    classList: {names: new Set(), toggle(name, on) { if (on) this.names.add(name); else this.names.delete(name); }, add(name) { this.names.add(name); }},
    append(...items) { this.children.push(...items); },
    replaceChildren(...items) { this.children = items; },
    setAttribute(name, value) { this.attributes[name] = value; },
    closest() { return this; },
    get parentElement() { return element(); }
  };
}
const elements = {};
const documentStub = {
  getElementById(id) {
    if (id === 'pressure-cards') return null;
    return elements[id] || (elements[id] = element());
  },
  createElement() { return element(); },
  createElementNS(namespace, tag) { const el = element(); el.tag = tag; return el; },
  querySelectorAll() { return []; }
};
const checks = `
const assert = (value, message) => { if (!value) throw new Error(message); };
const channel = {name:'Slam tank',unit:'%',enabled:true,valid:true,latestValid:true,stale:false,rangeError:false,
 value:120,clamped:100,percent:100,levelM:2.4,latestLevelM:2.4,latestValue:120,milliamps:11.68,
 latestMilliamps:11.68,module:11.68,raw:2200,integer:11,floatWords:[0x413a,0xe148],
 rawAddress:0,integerAddress:100,floatAddress:200,min:0,max:100,overFull:true,tankFullM:2};
const history = {forecastReady:false,fullReached:true,timeSynced:true,timeConsistent:true,
 storageOk:true,tankFullM:2,legacyArchiveAvailable:true,channelEnabled:true};
const state = {channels:[channel],history,modbus:{connected:true,enabled:true,stale:false,blocks:[]},
 wifi:{connected:true,ip:'test'},uptimeMs:1000,firmwareVersion:'v1.2.3'};
render(state);
assert($('firmware-version').textContent === 'v1.2.3', 'Overview must show the running firmware version');
assert($('github-current').textContent === 'v1.2.3', 'Update section must show the same running version');
history.filesystem = {totalBytes:2097152,usedBytes:524288,freeBytes:1572864};
render(state);
const storageValue = i => $('history-storage').children[i].children[1].textContent;
assert(storageValue(0).includes('1,50 MiB') && storageValue(0).includes('75,0 %'), 'Free history storage and percentage missing');
assert(storageValue(1).includes('512,0 KiB') && storageValue(2).includes('2,00 MiB'), 'Used and total storage missing');
history.filesystem.freeBytes=0; render(state);
assert(storageValue(0).includes('0 byte') && storageValue(0).includes('0,0 %'), 'Full storage must show zero free space');
history.filesystem={totalBytes:null,usedBytes:null,freeBytes:null}; render(state);
assert([0,1,2].every(i => storageValue(i) === 'Ej tillgängligt'), 'Unavailable storage must not appear empty');
assert($('value-0').textContent.includes('120'), 'Numeric level must exceed 100%');
assert($('tank-percent').textContent.includes('120'), 'Tank numeric label must exceed 100%');
assert($('tank-fill').style.height === '100%', 'Only graphic fill must be capped');
assert(!$('tank-overfull').hidden && $('tank-overfull').textContent.includes('120'), 'Overfull warning missing');
assert(!$('legacy-archive').hidden, 'Legacy archive link missing');
assert($('forecast').children[1].children[1].textContent === 'Gränsen uppnådd', 'Reached threshold must not require trend');
assert($('history-message').textContent.includes('Preliminär'), 'Forecast must be marked preliminary');
assert($('diagnostic-rows').children[0].children.length === 9, 'Diagnostics must have a separate metre column');
renderHistory({points:[[1800000000,110,1],[1800003600,120,1]],emptyings:[],days:30,sampleSeconds:3600,nowUtc:1800003600});
const dots = $('history-chart').children.filter(el => el.tag === 'circle');
assert(dots.length === 2 && dots.every(el => el.attributes.cy >= 25 && el.attributes.cy <= 215), 'Overfull points must fit the graph');
renderHistory({points:[[1800000000,80,1],[1800003600,81,1]],emptyings:[],days:30,sampleSeconds:3600,nowUtc:1800003600+100*86400,channelEnabled:false});
assert($('history-chart').children.filter(el => el.tag === 'circle').every(el => el.attributes.cx >= 45 && el.attributes.cx <= 885), 'Paused history must remain visible after a long shutdown');
state.channels.push(...[1,2,3].map(i => ({...channel,enabled:false,valid:false,latestValid:false,stale:true,rangeError:true})));
render(state);
assert($('offline').hidden, 'Inactive reserves must not trigger a global measurement warning');
assert($('state-1').textContent === 'Ej ansluten' && !$('state-1').classList.names.has('error'), 'Disabled reserve must be neutral');
assert($('value-1').textContent === '—', 'Disabled values must be hidden');
assert($('diagnostic-rows').children[1].children[8].textContent.includes('inaktiverad'), 'Diagnostics must mark disabled channels');
channel.enabled=false; history.channelEnabled=false; history.fullReached=false;
render(state);
assert($('tank-overfull').hidden && $('tank-fill').style.height === '0%', 'Disabled tank must not show overfull warning');
assert($('state-0').textContent === 'Ej ansluten' && $('history-message').textContent.includes('pausade'), 'Disabled tank/history status missing');
state.modbus.connected=false; render(state);
assert(!$('offline').hidden && $('connection').textContent.includes('kommunikationsfel'), 'Modbus errors must remain visible with all channels disabled');
offline();
assert($('state-0').textContent === 'Ej ansluten' && $('state-1').textContent === 'Ej ansluten', 'Network loss must not label disabled channels faulty');
channel.enabled=true; channel.value=50; channel.percent=50; channel.overFull=false; history.channelEnabled=true;
state.modbus.connected=true; render(state);
assert($('state-0').textContent === 'Signal OK' && $('value-0').textContent.includes('50'), 'Re-enabled channel must recover without stale state');
print('UI numeric overflow, warning, graphic cap, metres, full threshold and graph: OK');
`;
new Function('document','setTimeout','clearTimeout','setInterval','fetch','performance','AbortController',
  ByteArray.toString(bytes) + checks)(documentStub, () => 0, () => {}, () => 0,
  () => new Promise(() => {}), {now: () => 0}, function() { this.signal = {}; });
