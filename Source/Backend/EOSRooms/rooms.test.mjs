import test from "node:test";
import assert from "node:assert/strict";
import { marshall, unmarshall } from "@aws-sdk/util-dynamodb";
import { BUILD, LEASE, REUSE_DELAY, createRoomHandler } from "./rooms.mjs";

const region = "ap-south-1", poolId = "test-pool", clientId = "test-client";
const host = "a".repeat(32), otherHost = "b".repeat(32), attempt = "c".repeat(32);
function fixture(codeValues = ["1234", "2345", "3456"]) {
  const rows = new Map(); let clock = 1000, allocated = 0, identities = 0, calls = 0, transactionPause = null;
  const conditional = name => Object.assign(new Error(name), { name });
  function allowed(part, item) {
    const names = part.ExpressionAttributeNames || {}, values = unmarshall(part.ExpressionAttributeValues || {});
    const expression = (part.ConditionExpression || "").replace(/#[a-zA-Z]+/g, v => names[v]);
    if (!expression) return true;
    return expression.split(" OR ").some(option => option.split(" AND ").every(term => {
      const missing = /^attribute_not_exists\((\w+)\)$/.exec(term);
      if (missing) return !item || !Object.hasOwn(item, missing[1]);
      const compare = /^(\w+) (<=|>=|<>|=|<|>) (:\w+)$/.exec(term);
      assert.ok(compare, `Unsupported fixture condition ${term}`);
      const left = item?.[compare[1]], right = values[compare[3]];
      return { "=": () => left === right, "<>": () => left !== right, "<": () => left < right, ">": () => left > right,
        "<=": () => left <= right, ">=": () => left >= right }[compare[2]]();
    }));
  }
  function apply(part) {
    if (part.Item) { const item = unmarshall(part.Item); rows.set(item.databaseid, item); return; }
    const key = unmarshall(part.Key).databaseid, item = { ...(rows.get(key) || { databaseid: key }) };
    const values = unmarshall(part.ExpressionAttributeValues), names = part.ExpressionAttributeNames || {};
    const expression = part.UpdateExpression.replace(/#[a-zA-Z]+/g, v => names[v]);
    const set = /SET (.*?)(?: ADD |$)/.exec(expression);
    if (set) for (const assignment of set[1].split(", ")) {
      const [field, value] = assignment.split(" = "); item[field] = values[value];
    }
    const add = /ADD (\w+) (:\w+)/.exec(expression);
    if (add) item[add[1]] = (item[add[1]] || 0) + values[add[2]];
    rows.set(key, item);
  }
  const dynamo = { async send(command) {
    calls++; await Promise.resolve();
    const input = command.input;
    if (command.constructor.name === "GetItemCommand") {
      const row = rows.get(unmarshall(input.Key).databaseid); return { Item: row ? marshall(structuredClone(row)) : undefined };
    }
    if (command.constructor.name === "TransactWriteItemsCommand") {
      if (transactionPause) { const pause = transactionPause; transactionPause = null; pause.started(); await pause.wait; }
      const parts = input.TransactItems.map(x => x.Put || x.Update);
      for (const part of parts) {
        const key = unmarshall(part.Item || part.Key).databaseid;
        if (!allowed(part, rows.get(key))) throw conditional("TransactionCanceledException");
      }
      parts.forEach(apply); return {};
    }
    if (["PutItemCommand", "UpdateItemCommand"].includes(command.constructor.name)) {
      const key = unmarshall(input.Item || input.Key).databaseid;
      if (!allowed(input, rows.get(key))) throw conditional("ConditionalCheckFailedException");
      apply(input); return {};
    }
    throw new Error(`Unexpected command ${command.constructor.name}`);
  } };
  const cognito = { async send(command) {
    const claims = JSON.parse(Buffer.from(command.input.AccessToken.split(".")[1], "base64url").toString());
    if (command.input.AccessToken.endsWith("forged")) throw conditional("NotAuthorizedException");
    return { UserAttributes: [{ Name: "sub", Value: claims.sub }] };
  } };
  const handler = createRoomHandler({ cognito, dynamo, region, poolId, clientId,
    verifyEOS: async (proof, puid) => { if (proof !== `proof:${puid}`) throw Object.assign(new Error("Bad EOS identity"), { name: "UNAUTHORIZED", expected: true }); },
    now: () => clock, nextCode: () => codeValues[Math.min(allocated++, codeValues.length - 1)],
    nextId: () => (++identities).toString(16).padStart(32,"0") });
  async function call(operation, input = {}, owner = "host", auth = {}) {
    const token = `header.${Buffer.from(JSON.stringify({ iss: `https://cognito-idp.${region}.amazonaws.com/${poolId}`,
      client_id: clientId, token_use: "access", sub: owner, ...auth })).toString("base64url")}.signature`;
    const output = await handler({ headers: { Authorization: `Bearer ${token}` }, body: JSON.stringify({ operation, buildVersion: BUILD, ...input }) });
    return JSON.parse(output.body);
  }
  const create = (input = {}, owner = "host") => call("create", { requestId: attempt, hostId: host, eosIdToken: `proof:${host}`, ...input }, owner);
  return { rows, call, create, tick: seconds => clock += seconds, calls: () => calls, handler,
    pauseNextTransaction() {
      let resume, started; const wait = new Promise(r=>resume=r), ready = new Promise(r=>started=r);
      transactionPause = {wait,started}; return {resume,ready};
    }
  };
}

test("a reserved code activates, resolves and closes for its owner", async () => {
  const f = fixture(), room = await f.create(); assert.equal(room.code,"1234"); assert.match(room.ticket,/^[a-f0-9]{32}$/);
  assert.equal((await f.call("resolve",{code:room.code},"friend")).code,"ROOM_OPENING");
  assert.equal((await f.call("renew",room)).ok,true);
  assert.deepEqual(await f.call("resolve",{code:room.code},"friend"),room);
  assert.equal((await f.call("resolve",{code:room.code})).code,"OWN_ROOM");
  assert.equal((await f.call("close",{requestId:attempt,roomId:room.roomId})).ok,true);
  assert.equal((await f.call("resolve",{code:room.code},"friend")).code,"ROOM_CLOSED");
});
test("concurrent retries reserve exactly one room for an attempt", async () => {
  const f = fixture(); const [first, retry] = await Promise.all([f.create(),f.create()]);
  assert.deepEqual(first,retry); assert.equal([...f.rows.keys()].filter(k=>k.startsWith("ROOM#")).length,1);
  assert.equal((await f.create({requestId:"d".repeat(32)})).code,"ROOM_ACTIVE");
});
test("colliding hosts receive different active codes", async () => {
  const f = fixture(["1234","1234","5678"]);
  const first = await f.create(); const second = await f.create({hostId:otherHost,eosIdToken:`proof:${otherHost}`},"friend");
  assert.equal(first.code,"1234"); assert.equal(second.code,"5678"); assert.notEqual(first.roomId,second.roomId);
});
test("cancellation before create prevents a delayed create", async () => {
  const f = fixture(); await f.call("close",{requestId:attempt});
  assert.equal((await f.create()).code,"ROOM_CLOSED");
  assert.equal([...f.rows.keys()].some(k=>k.startsWith("ROOM#")),false);
});
test("wrong accounts and generations cannot change a room", async () => {
  const f = fixture(), room = await f.create(); await f.call("renew",room);
  assert.equal((await f.call("renew",room,"friend")).code,"ROOM_CLOSED");
  await f.call("close",{requestId:attempt,roomId:room.roomId},"friend");
  assert.equal((await f.call("resolve",{code:room.code},"friend")).ok,true);
  assert.equal((await f.call("close",{requestId:attempt,roomId:"f".repeat(32)})).ok,false);
});
test("expiry is enforced before TTL deletion and renewal extends a live lease", async () => {
  const f = fixture(), room = await f.create(); await f.call("renew",room);
  f.tick(LEASE-1); assert.equal((await f.call("renew",room)).ok,true);
  assert.ok(f.rows.get(`REQUEST#host#${attempt}`).expiresAt > 1000 + 86400, "renewal preserves the idempotency/close record for a long-lived room");
  f.tick(LEASE); assert.equal((await f.call("resolve",{code:room.code},"friend")).code,"ROOM_CLOSED");
  assert.equal((await f.call("renew",room)).code,"ROOM_CLOSED"); assert.ok(f.rows.has(`ROOM#${room.code}`));
});
test("reuse delay and generation fence protect a new room from old callbacks", async () => {
  const f = fixture(["1234"]), first = await f.create();
  await f.call("close",{requestId:attempt,roomId:first.roomId});
  assert.equal((await f.create({requestId:"d".repeat(32)})).code,"ROOM_BUSY");
  f.tick(REUSE_DELAY); const second = await f.create({requestId:"e".repeat(32)}); assert.equal(second.ok,true);
  await f.call("renew",second); await f.call("close",{requestId:attempt,roomId:first.roomId});
  assert.equal((await f.call("renew",first)).code,"ROOM_CLOSED");
  assert.deepEqual(await f.call("resolve",{code:second.code},"friend"),second);
});
test("invalid code, build and EOS proof are rejected", async () => {
  const f = fixture();
  for (const code of ["123","0123","12345","RL3-1234","12a4",1234]) assert.equal((await f.call("resolve",{code})).code,"INVALID_CODE");
  assert.equal((await f.call("create",{buildVersion:"old"})).code,"BUILD_MISMATCH");
  assert.equal((await f.create({eosIdToken:"forged"})).code,"UNAUTHORIZED");
  assert.equal([...f.rows.keys()].some(k=>k.startsWith("ROOM#")),false);
});
test("anonymous and wrong-pool requests cause no database writes", async () => {
  const f = fixture();
  const anonymous = await f.handler({body:JSON.stringify({operation:"resolve",code:"1234",buildVersion:BUILD})});
  assert.equal(JSON.parse(anonymous.body).code,"UNAUTHORIZED");
  assert.equal((await f.call("resolve",{code:"1234"},"host",{client_id:"wrong"})).code,"UNAUTHORIZED");
  assert.equal(f.calls(),0);
});
test("lookup attempts are limited per account and recover next minute", async () => {
  const f = fixture(); for (let i=0;i<10;i++) assert.equal((await f.call("resolve",{code:"9999"},"friend")).code,"ROOM_CLOSED");
  assert.equal((await f.call("resolve",{code:"9999"},"friend")).code,"RATE_LIMITED");
  assert.equal((await f.call("resolve",{code:"9999"},"another")).code,"ROOM_CLOSED");
  f.tick(60); assert.equal((await f.call("resolve",{code:"9999"},"friend")).code,"ROOM_CLOSED");
});
test("an in-flight renewal cannot revive a room closed a second later", async () => {
  const f = fixture(), room = await f.create(); await f.call("renew",room);
  const pause = f.pauseNextTransaction(), renewal = f.call("renew",room);
  await pause.ready; f.tick(1);
  assert.equal((await f.call("close",{requestId:attempt,roomId:room.roomId})).ok,true);
  pause.resume(); assert.equal((await renewal).code,"ROOM_CLOSED");
  assert.equal((await f.call("resolve",{code:room.code},"friend")).code,"ROOM_CLOSED");
});
