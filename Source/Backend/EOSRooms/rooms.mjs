import { randomBytes, randomInt } from "node:crypto";
import { GetUserCommand } from "@aws-sdk/client-cognito-identity-provider";
import { GetItemCommand, PutItemCommand, UpdateItemCommand, TransactWriteItemsCommand } from "@aws-sdk/client-dynamodb";
import { marshall, unmarshall } from "@aws-sdk/util-dynamodb";

export const BUILD = "EOSRooms-20261126-3";
export const LEASE = 120, REUSE_DELAY = 300;
const id = value => typeof value === "string" && /^[a-f0-9]{32}$/i.test(value) && !/^0+$/.test(value);
const code = value => typeof value === "string" && /^[1-9][0-9]{3}$/.test(value);
const error = (name, message) => Object.assign(new Error(message), { name, expected: true });

export function createRoomHandler({ cognito, dynamo, verifyEOS, region, poolId, clientId,
  table = "RushlineRooms", now = () => Math.floor(Date.now() / 1000), nextCode = () => String(randomInt(1000, 10000)),
  nextId = () => randomBytes(16).toString("hex") }) {
  const read = async key => {
    const { Item } = await dynamo.send(new GetItemCommand({ TableName: table, Key: marshall({ databaseid: key }), ConsistentRead: true }));
    return Item ? unmarshall(Item) : null;
  };
  const put = (item, condition, values) => ({ Put: { TableName: table, Item: marshall(item),
    ...(condition ? { ConditionExpression: condition } : {}), ...(values ? { ExpressionAttributeValues: marshall(values) } : {}) } });
  const update = (key, expression, condition, values, names) => ({ Update: { TableName: table,
    Key: marshall({ databaseid: key }), UpdateExpression: expression, ConditionExpression: condition,
    ExpressionAttributeValues: marshall(values), ...(names ? { ExpressionAttributeNames: names } : {}) } });
  async function account(event) {
    const auth = event.headers?.Authorization || event.headers?.authorization || "";
    const token = auth.startsWith("Bearer ") ? auth.slice(7) : "";
    let claims;
    try { claims = JSON.parse(Buffer.from(token.split(".")[1], "base64url").toString()); }
    catch { throw error("UNAUTHORIZED", "Sign in to use room codes."); }
    if (claims.iss !== `https://cognito-idp.${region}.amazonaws.com/${poolId}` || claims.client_id !== clientId || claims.token_use !== "access")
      throw error("UNAUTHORIZED", "Use your Rushline session to access rooms.");
    let user;
    try { user = await cognito.send(new GetUserCommand({ AccessToken: token })); }
    catch (e) {
      if (["NotAuthorizedException", "UserNotFoundException"].includes(e.name)) throw error("UNAUTHORIZED", "Your session expired. Sign in again.");
      throw e;
    }
    const subject = user.UserAttributes.find(a => a.Name === "sub")?.Value;
    if (!subject || subject !== claims.sub) throw error("UNAUTHORIZED", "Your account could not be verified.");
    return subject;
  }
  async function rate(owner, operation, seconds, max) {
    const timestamp = now(), bucket = Math.floor(timestamp / seconds);
    try {
      await dynamo.send(new UpdateItemCommand({ TableName: table,
        Key: marshall({ databaseid: `RATE#${owner}#${operation}#${bucket}` }),
        UpdateExpression: "SET expiresAt = :ttl ADD attempts :one",
        ConditionExpression: "attribute_not_exists(attempts) OR attempts < :max",
        ExpressionAttributeValues: marshall({ ":ttl": timestamp + seconds * 2, ":one": 1, ":max": max }) }));
    } catch (e) {
      if (e.name === "ConditionalCheckFailedException") throw error("RATE_LIMITED", "Too many attempts. Please wait a minute and try again.");
      throw e;
    }
  }
  function invitation(room) {
    return { ok: true, code: room.code, roomId: room.roomId, hostId: room.hostId,
      ticket: room.ticket, buildVersion: room.buildVersion };
  }
  async function create(owner, input) {
    if (!id(input.requestId) || !id(input.hostId) || typeof input.eosIdToken !== "string" || input.eosIdToken.length > 12000)
      throw error("INVALID_ROOM", "The room identity is invalid. Please try hosting again.");
    await verifyEOS(input.eosIdToken, input.hostId, owner);
    const requestKey = `REQUEST#${owner}#${input.requestId}`, ownerKey = `OWNER#${owner}`;
    for (let attempt = 0; attempt < 32; attempt++) {
      const timestamp = now();
      const prior = await read(requestKey);
      if (prior) {
        if (prior.state === "cancelled" || prior.state === "closed") throw error("ROOM_CLOSED", "This hosting attempt was cancelled. Host a new room.");
        const room = await read(`ROOM#${prior.code}`);
        if (room?.roomId === prior.roomId && room.leaseUntil > timestamp && room.state !== "closed") return invitation(room);
        throw error("ROOM_CLOSED", "This room has expired. Host a new room.");
      }
      const previousOwner = await read(ownerKey);
      if (previousOwner?.leaseUntil > timestamp) throw error("ROOM_ACTIVE", "You already have a room open. Close it before hosting another.");
      const value = nextCode(), roomId = nextId();
      if (!code(value) || !id(roomId)) throw new Error("Invalid allocation source");
      const room = { databaseid: `ROOM#${value}`, code: value, roomId, owner, hostId: input.hostId.toLowerCase(),
        ticket: nextId(), requestId: input.requestId, buildVersion: BUILD, state: "opening", leaseUntil: timestamp + LEASE,
        reusableAt: timestamp + LEASE + REUSE_DELAY, expiresAt: timestamp + LEASE + REUSE_DELAY };
      try {
        await dynamo.send(new TransactWriteItemsCommand({ TransactItems: [
          put(room, "attribute_not_exists(databaseid) OR reusableAt <= :now", { ":now": timestamp }),
          put({ databaseid: ownerKey, code: value, roomId, leaseUntil: room.leaseUntil, expiresAt: room.expiresAt },
            "attribute_not_exists(databaseid) OR leaseUntil <= :now", { ":now": timestamp }),
          put({ databaseid: requestKey, code: value, roomId, state: "opening", expiresAt: timestamp + 86400 }, "attribute_not_exists(databaseid)")
        ] }));
        return invitation(room);
      } catch (e) { if (e.name !== "TransactionCanceledException") throw e; }
    }
    throw error("ROOM_BUSY", "A room code could not be reserved. Please try again shortly.");
  }
  async function resolve(owner, input) {
    if (!code(input.code)) throw error("INVALID_CODE", "Enter the four-digit code shared by your host.");
    const room = await read(`ROOM#${input.code}`);
    if (!room || room.leaseUntil <= now() || room.state === "closed") throw error("ROOM_CLOSED", "This room is closed or its code expired. Ask the host for a new code.");
    if (room.owner === owner) throw error("OWN_ROOM", "This is your own room. Ask your friend to host.");
    if (room.state !== "active") throw error("ROOM_OPENING", "The host is opening the room. Try again shortly.");
    if (room.buildVersion !== BUILD) throw error("BUILD_MISMATCH", "Both players must use the same Rushline download.");
    return invitation(room);
  }
  async function renew(owner, input) {
    if (!code(input.code) || !id(input.roomId)) throw error("INVALID_ROOM", "The room identity is invalid.");
    const timestamp = now();
    const room = await read(`ROOM#${input.code}`);
    if (!room || room.owner !== owner || room.roomId !== input.roomId || room.leaseUntil <= timestamp || room.state === "closed")
      throw error("ROOM_CLOSED", "This room is closed or its lease expired.");
    const values = { ":owner": owner, ":id": input.roomId, ":now": timestamp, ":lease": timestamp + LEASE,
      ":reuse": timestamp + LEASE + REUSE_DELAY, ":active": "active", ":closed": "closed" };
    try {
      await dynamo.send(new TransactWriteItemsCommand({ TransactItems: [
        update(room.databaseid, "SET #state = :active, leaseUntil = :lease, reusableAt = :reuse, expiresAt = :reuse",
          "#owner = :owner AND roomId = :id AND leaseUntil > :now AND #state <> :closed", values, { "#state": "state", "#owner": "owner" }),
        update(`OWNER#${owner}`, "SET leaseUntil = :lease, expiresAt = :reuse", "roomId = :id AND leaseUntil > :now",
          { ":id": input.roomId, ":now": timestamp, ":lease": timestamp + LEASE, ":reuse": timestamp + LEASE + REUSE_DELAY }),
        update(`REQUEST#${owner}#${room.requestId}`, "SET expiresAt = :ttl", "roomId = :id",
          { ":id": input.roomId, ":ttl": timestamp + 86400 })
      ] }));
    } catch (e) { if (e.name === "TransactionCanceledException") throw error("ROOM_CLOSED", "This room is closed or its lease expired."); throw e; }
    return { ok: true, code: room.code, roomId: room.roomId, leaseUntil: timestamp + LEASE };
  }
  async function close(owner, input) {
    if (!id(input.requestId) || (input.roomId !== undefined && !id(input.roomId))) throw error("INVALID_ROOM", "The room identity is invalid.");
    const key = `REQUEST#${owner}#${input.requestId}`;
    for (let attempt = 0; attempt < 4; attempt++) {
      const timestamp = now(), request = await read(key);
      if (!request) {
        try {
          await dynamo.send(new PutItemCommand({ TableName: table, Item: marshall({ databaseid: key,
            state: "cancelled", expiresAt: timestamp + 86400 }), ConditionExpression: "attribute_not_exists(databaseid)" }));
          return { ok: true };
        } catch (e) { if (e.name === "ConditionalCheckFailedException") continue; throw e; }
      }
      if (["closed", "cancelled"].includes(request.state)) return { ok: true };
      if (input.roomId && input.roomId !== request.roomId) throw error("ROOM_CLOSED", "The room identity changed.");
      const [room, currentOwner] = await Promise.all([read(`ROOM#${request.code}`), read(`OWNER#${owner}`)]);
      const operations = [update(key, "SET #state = :closed", "roomId = :id",
        { ":closed": "closed", ":id": request.roomId }, { "#state": "state" })];
      if (room?.roomId === request.roomId && room.owner === owner)
        operations.push(update(room.databaseid, "SET #state = :closed, leaseUntil = :now, reusableAt = :reuse, expiresAt = :reuse",
          "roomId = :id AND #owner = :owner", { ":id": request.roomId, ":owner": owner, ":closed": "closed",
            ":now": timestamp, ":reuse": timestamp + REUSE_DELAY }, { "#state": "state", "#owner": "owner" }));
      if (currentOwner?.roomId === request.roomId)
        operations.push(update(`OWNER#${owner}`, "SET leaseUntil = :now", "roomId = :id", { ":id": request.roomId, ":now": timestamp }));
      try { await dynamo.send(new TransactWriteItemsCommand({ TransactItems: operations })); return { ok: true }; }
      catch (e) { if (e.name !== "TransactionCanceledException") throw e; }
    }
    throw error("RETRY", "The room could not be closed yet. Please retry.");
  }
  return async event => {
    let response;
    try {
      if (typeof event.body !== "string" || Buffer.byteLength(event.body) > 24576) throw error("INVALID_ROOM", "The room request is invalid.");
      let input; try { input = JSON.parse(event.body); } catch { throw error("INVALID_ROOM", "The room request is invalid."); }
      if (!input || Array.isArray(input) || typeof input !== "object") throw error("INVALID_ROOM", "The room request is invalid.");
      const owner = await account(event);
      if (input.buildVersion !== BUILD) throw error("BUILD_MISMATCH", "Both players must use the latest Rushline download.");
      const handlers = { create, resolve, renew, close };
      if (!Object.hasOwn(handlers, input.operation)) throw error("INVALID_ROOM", "The room action is invalid.");
      await rate(owner, input.operation, 60, input.operation === "renew" ? 20 : input.operation === "close" ? 30 : 10);
      response = await handlers[input.operation](owner, input);
    } catch (e) {
      if (!e.expected) console.error("Room operation failed", e.name);
      response = { ok: false, code: e.expected ? e.name : "RETRY",
        errorMessage: e.expected ? e.message : "The room service is unavailable. Please try again." };
    }
    return { statusCode: 200, headers: { "Content-Type": "application/json", "Cache-Control": "no-store" }, body: JSON.stringify(response) };
  };
}
