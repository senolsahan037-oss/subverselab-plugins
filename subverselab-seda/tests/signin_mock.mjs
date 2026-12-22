// The site's own api/trialGrant.js over an in-memory database with a throwaway key: only for tests/signin_check.cpp, on 127.0.0.1.
//   node tests/signin_mock.mjs <port> <folder>    writes <folder>/key.txt (JUCE "e,n")
//   GET /mock/set?owned=0|1&down=0|1&hang=0|1&shift=<ms>&approve=0|1      GET /mock/state
import http from 'node:http';
import { writeFileSync } from 'node:fs';
import { generateKeyPairSync } from 'node:crypto';
import { fileURLToPath } from 'node:url';
const tg = await import(new URL('../../../Infrastructure/CloudRun/subverselab-v2/api/trialGrant.js', import.meta.url).href);
const [port, folder] = process.argv.slice(2);
const docs = new Map(); const clone = (v) => (v === undefined ? undefined : JSON.parse(JSON.stringify(v)));
const snap = (p) => ({ exists: docs.has(p), data: () => clone(docs.get(p)) });
const ref = (p) => ({ path: p, get: async () => snap(p), set: async (d) => { docs.set(p, clone(d)); } });
const db = {
  collection: (c) => ({ doc: (id) => ref(`${c}/${id}`), where: (f, _o, v) => ({ get: async () => ({ docs: [...docs.keys()].filter((p) => p.startsWith(`${c}/`) && docs.get(p)[f] === v).map((p) => ({ ...snap(p), ref: ref(p) })) }) }) }),
  async runTransaction(fn) { const w = []; const r = await fn({ get: async (d) => snap(d.path), set: (d, x) => w.push(() => docs.set(d.path, clone(x))), update: (d, x) => w.push(() => docs.set(d.path, { ...docs.get(d.path), ...clone(x) })) }); w.forEach((f) => f()); return r; },
};
const { privateKey, publicKey } = generateKeyPairSync('rsa', { modulusLength: 2048 });
writeFileSync(`${folder}/key.txt`, tg.publicKeyJuce(publicKey));
const s = { owned: 0, down: 0, hang: 0, shift: 0, approve: 1 }; const seen = { start: 0, poll: 0, refresh: 0, trial: 0, answer: '', product: '' };
const svc = tg.createTrialService({ getAdmin: async () => ({ db }), getKey: () => tg.loadSigningKey(privateKey), now: () => Date.now() + s.shift,
  ownedVia: async (_a, _c, slug) => (s.owned && slug === 'seda' ? 'lemonsqueezy' : null), lookupUser: async () => ({ email: 'buyer@example.com', proven: true }) });
const routes = {
  '/api/trial/start': (b) => { seen.trial += 1; return svc.trialStart(b); },
  '/api/device/start': (b) => { seen.start += 1; seen.product = b.product; return svc.deviceStart(b); },
  '/api/device/poll': async (b) => {   // the browser page: the buyer presses the button before each poll
    seen.poll += 1; const d = docs.get(`device_codes/${b.device_code}`);
    if (s.approve && d?.status === 'pending') { const a = await svc.deviceApprove({ user_code: d.user_code, caller: { uid: 'buyer', email: 'buyer@example.com', proven: true } }); seen.answer = a.body.error || 'ok'; }
    return svc.devicePoll(b);
  },
  '/api/grant/refresh': (b) => { seen.refresh += 1; return svc.grantRefresh(b); },
};
http.createServer((q, r) => {
  let body = ''; q.on('data', (c) => { body += c; }); q.on('end', async () => {
    const u = new URL(q.url, 'http://x'); const json = (code, o) => { r.writeHead(code, { 'Content-Type': 'application/json' }); r.end(JSON.stringify(o)); };
    if (u.pathname === '/mock/set') { for (const [k, v] of u.searchParams) s[k] = Number(v); json(200, s); return; }
    if (u.pathname === '/mock/state') { json(200, seen); return; }
    if (s.hang) return;                                                     // never answers
    if (s.down) { r.writeHead(503); r.end('Service unavailable'); return; }
    try { const a = await routes[u.pathname](JSON.parse(body)); json(a.status, a.body); } catch (e) { console.error(e); r.writeHead(503); r.end('Service unavailable'); }
  });
}).listen(Number(port), '127.0.0.1', () => writeFileSync(`${folder}/ready`, '1'));
setTimeout(() => process.exit(0), 120000);                                  // never left behind
