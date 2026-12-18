// Exercise the embedded page's sign-in and streaming credential selection.
const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const js = fs.readFileSync(__dirname + '/../main/portal.html','utf8').split('<script>')[1].split('</script>')[0];
new vm.Script(js);
const fields = {}, sessions = [], token = 'd'.repeat(64), stream = 'c'.repeat(32);
const ctx = {document:{getElementById:id=>fields[id]??={add(){}, value:''}},
  Option:class {}, URL, location:new URL('https://ksdr.local/'),
  WebSocket:class {constructor(url, protocols){sessions.push([url.href,protocols])}},
  fetch: async()=>({ok:true,json:async()=>({token,stream,change:false})}),
  view(){},msg(){},refresh(){}};
vm.runInNewContext(js.slice(js.indexOf('const $='),js.indexOf('async function streamData'))+
  js.slice(js.indexOf('function api('),js.indexOf("$('change').onsubmit")),ctx);
(async()=>{
  await fields.login.onsubmit({preventDefault(){}});
  assert.equal(sessions.length,1);
  assert.equal(sessions[0][0],'wss://ksdr.local/stream');
  const header=sessions[0][1].join(', ');
  assert.equal(header,'ksdr-v1, '+stream);
  assert(header.length<49);
  console.log('Portal JS parsed and mocked login selected a 41-byte stream header.');
})().catch(e=>{console.error(e);process.exitCode=1});
