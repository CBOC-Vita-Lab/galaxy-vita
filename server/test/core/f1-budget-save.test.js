// F1 (28 Nov 2026): the day's budget counts survive short object lives. Before, the counts were saved only every 200 object requests, so
// scattered traffic (a few requests, then eviction) was forgotten and the admin page read 1-2 against hundreds of real requests.
import { describe, it, expect } from 'vitest';
import { createBudget, SAVE_EVERY } from '../../src/core/budget.js';

const DAY = 86400_000;
const cal = { dayIndex: (t) => Math.floor(t / DAY), secondsToMidnight: (t) => Math.ceil((DAY - (t % DAY)) / 1000) };
const cfg = { dailyBudget: 100000, liveReservePct: 20, objectBudget: 100000, abuse: {}, reserve: {} };
function store() {
  const kv = new Map();
  const db = {
    writes: 0, fail: false,
    get: (q, k) => (kv.has(k) ? { value: kv.get(k) } : null),
    run: (q, k, v) => { if (db.fail) throw new Error('storage down'); db.writes++; kv.set(k, v); },
  };
  return db;
}
const life = (db) => createBudget(db, cfg, 1, cal);
const req = (b, t) => { b.touch(t); const r = b.admit(t, false, {}); b.settle(t); return r; };

describe('F1 budget saves', () => {
  it('a one-request life is saved at once, so many short lives keep the real count (never more)', () => {
    const db = store(); const t = 5 * DAY + 1000;
    for (let i = 0; i < 30; i++) { const b = life(db); req(b, t + i); }
    const b = life(db);
    const s = b.status(t + 100);
    expect(s.objectRequests).toBe(30);
    expect(s.used).toBe(30); // the admitted count too: the save is at the end of the request (settle), after admit
  });
  it('a restart forgets at most SAVE_EVERY - 1 object requests and adds no margin', () => {
    const db = store(); const t = 5 * DAY;
    let total = 0;
    for (let l = 0; l < 20; l++) { const b = life(db); const k = 1 + ((l * 7) % 45); for (let i = 0; i < k; i++) req(b, t + l); total += k; }
    const s = life(db).status(t + 99);
    expect(s.objectRequests).toBeLessThanOrEqual(total);
    expect(s.objectRequests).toBeGreaterThanOrEqual(total - 20 * (SAVE_EVERY - 1));
  });
  it('the alarm is counted and saves what is unsaved (the trailing save of a short burst)', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    for (let i = 0; i < 5; i++) req(b, t + i);
    b.alarm(t + 60_000);
    const s = life(db).status(t + 61_000);
    expect(s.objectRequests).toBe(6);
    expect(s.used).toBe(5);
  });
  it('steady traffic saves about once per SAVE_EVERY requests, not per request', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    for (let i = 0; i < 400; i++) req(b, t + i);
    expect(db.writes).toBeLessThanOrEqual(400 / SAVE_EVERY + 2);
    expect(db.writes).toBeGreaterThanOrEqual(400 / SAVE_EVERY - 1);
  });
  it('a new UTC day saves on its first request', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    for (let i = 0; i < 3; i++) req(b, t + i);
    req(b, t + DAY);
    expect(life(db).status(t + DAY + 5).objectRequests).toBe(1);
  });
  it('a failing save never fails the request and is retried on the next one', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    db.fail = true;
    expect(() => req(b, t)).not.toThrow();
    expect(() => b.alarm(t + 1)).not.toThrow();
    db.fail = false;
    req(b, t + 2);
    expect(life(db).status(t + 3).objectRequests).toBe(3);
  });
});

describe('F1 review follow-ups', () => {
  it('an alarm with nothing else unsaved writes nothing; a short life costs at most two saves', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    req(b, t);
    b.alarm(t + 60_000); // the request was saved at its end: nothing pending
    expect(db.writes).toBe(1);
    req(b, t + 61_000); // unsaved now
    b.alarm(t + 120_000); // trailing save
    expect(db.writes).toBe(2);
    for (let i = 0; i < 10; i++) b.alarm(t + 180_000 + i * 60_000); // idle live-room alarms
    expect(db.writes).toBeLessThanOrEqual(3);
  });
  it('a held request that resumes after midnight with its old time does not flip the day back', () => {
    const db = store(); const t = 6 * DAY - 10_000;
    const b = life(db);
    req(b, t);
    req(b, t + 20_000); // the new day
    b.admit(t + 5_000, false, {}); // a held poll resuming with the old `now`
    b.settle(t + 21_000);
    const s = b.status(t + 21_000);
    expect(s.day).toBe(6); // still the new day, with both of its requests
    expect(s.used).toBe(2);
    expect(life(db).status(t + 22_000).day).toBe(6);
  });
  it('interleaved requests: the first request held, the second one ends first and saves both counts', () => {
    const db = store(); const t = 5 * DAY;
    const b = life(db);
    b.touch(t); b.admit(t, false, {}); // request 1 (held, not ended)
    b.touch(t + 1); b.admit(t + 1, false, {}); b.settle(t + 1); // request 2 ends
    const s = life(db).status(t + 2);
    expect(s.objectRequests).toBe(2);
    expect(s.used).toBe(2);
  });
});

describe('F1 review round 2', () => {
  it('a life woken by its alarm saves the alarm count', () => {
    const db = store(); const t = 5 * DAY;
    life(db).alarm(t);
    expect(db.writes).toBe(1);
    expect(life(db).status(t + 1).objectRequests).toBe(1);
  });
  it('a stale call that reaches the SAVE_EVERY save after midnight stamps the new day', () => {
    const db = store(); const t = 6 * DAY - 10_000;
    const b = life(db);
    req(b, t);
    req(b, t + 20_000); // the new day (saved at its end)
    for (let i = 0; i < SAVE_EVERY + 1; i++) b.touch(t + 5_000); // held requests resuming with the old time
    const s = life(db).status(t + 30_000);
    expect(s.day).toBe(6);
    expect(s.objectRequests).toBeGreaterThanOrEqual(SAVE_EVERY);
  });
});

describe('F1 through the app (short object lives)', () => {
  it('ten one-request lives keep all ten requests in the admin counts', async () => {
    const { makeSmg } = await import('../smg-helpers.js');
    const { createApp } = await import('../../src/core/app.js');
    const s = makeSmg({ DAILY_REQUEST_BUDGET: '100000' });
    await s.call('GET', '/v1/info');
    const base = s.app.budget.status(s.clock.now);
    for (let i = 0; i < 10; i++) {
      const app = createApp({ sql: s.store.sql, tx: s.store.tx, env: s.env, now: () => s.clock.now });
      const r = await app.handle(new Request('https://test.invalid/v1/info', { headers: { 'cf-connecting-ip': `198.51.100.${i + 1}` } }));
      expect(r.status).toBe(200);
    }
    const app = createApp({ sql: s.store.sql, tx: s.store.tx, env: s.env, now: () => s.clock.now });
    const st = app.budget.status(s.clock.now);
    expect(st.objectRequests).toBe(base.objectRequests + 10);
    expect(st.used).toBe(base.used + 10);
  });
  it('the app alarm hook counts the alarm and does the trailing save', async () => {
    const { makeSmg } = await import('../smg-helpers.js');
    const { createApp } = await import('../../src/core/app.js');
    const s = makeSmg({ DAILY_REQUEST_BUDGET: '100000' });
    await s.call('GET', '/v1/info');
    const before = s.app.budget.status(s.clock.now).objectRequests;
    s.app.budget.touch(s.clock.now); // an unsaved object request (as from a request still held)
    s.app.touchAlarm();
    const st = createApp({ sql: s.store.sql, tx: s.store.tx, env: s.env, now: () => s.clock.now }).budget.status(s.clock.now);
    expect(st.objectRequests).toBe(before + 2);
  });
});
