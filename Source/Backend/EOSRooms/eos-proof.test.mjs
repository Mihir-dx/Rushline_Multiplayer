import test from "node:test";
import assert from "node:assert/strict";
import { generateKeyPair, SignJWT } from "jose";
import { createEOSVerifier } from "./verify-eos.mjs";

const { privateKey, publicKey } = await generateKeyPair("RS256");
const config = { clientId: "rushline-client", productId: "rushline-product", deploymentId: "rushline-deployment", sandboxId: "rushline-sandbox" };
const host = "0002eeea7ede499aa111aeebb0cdcfdb";
const timestamp = Math.floor(Date.now() / 1000);
const claims = { sub: host, aud: config.clientId, iss: "https://api.epicgames.dev/auth/v1/oauth", iat: timestamp,
  exp: timestamp + 3600, pfpid: config.productId, pfdid: config.deploymentId, pfsid: config.sandboxId };
const verify = createEOSVerifier(publicKey, config);
const signed = (payload = claims, key = privateKey) => new SignJWT(payload).setProtectedHeader({ alg: "RS256", kid: "test-key" }).sign(key);

test("signed EOS proof accepts the pfpid/pfsid/pfdid claim contract", async () => {
  await verify(await signed(), host);
});
test("proof requires the signed product, sandbox and deployment", async () => {
  for (const claim of ["pfpid", "pfsid", "pfdid"]) {
    await assert.rejects(verify(await signed({ ...claims, [claim]: "another-game" }), host), { name: "UNAUTHORIZED" });
    const missing = { ...claims }; delete missing[claim];
    await assert.rejects(verify(await signed(missing), host), { name: "UNAUTHORIZED" });
  }
});
test("proof rejects an altered signature and unsigned JWT", async () => {
  const unrelated = await generateKeyPair("RS256");
  await assert.rejects(verify(await signed(claims, unrelated.privateKey), host), { name: "UNAUTHORIZED" });
  const unsigned = Buffer.from(JSON.stringify({ alg: "none" })).toString("base64url") + "." + Buffer.from(JSON.stringify(claims)).toString("base64url") + ".";
  await assert.rejects(verify(unsigned, host), { name: "UNAUTHORIZED" });
});
test("proof rejects wrong host, audience and issuer", async () => {
  await assert.rejects(verify(await signed(), "another-host"), { name: "UNAUTHORIZED" });
  for (const claim of ["aud", "iss"]) await assert.rejects(verify(await signed({ ...claims, [claim]: "another-service" }), host), { name: "UNAUTHORIZED" });
  for (const iss of ["https://api.epicgames.dev/auth/v1", "https://api.epicgames.dev/auth/v1/oauth.evil"])
    await assert.rejects(verify(await signed({ ...claims, iss }), host), { name: "UNAUTHORIZED" });
});
test("proof rejects expired tokens and future issue times", async () => {
  await assert.rejects(verify(await signed({ ...claims, exp: timestamp - 60 }), host), { name: "UNAUTHORIZED" });
  await assert.rejects(verify(await signed({ ...claims, iat: timestamp + 60 }), host), { name: "UNAUTHORIZED" });
});
