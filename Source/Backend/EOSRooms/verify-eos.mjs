import { jwtVerify } from "jose";

export function createEOSVerifier(keys, config, now = () => Math.floor(Date.now() / 1000)) {
  return async (token, hostId) => {
    let payload;
    try {
      ({ payload } = await jwtVerify(token, keys, { algorithms: ["RS256"], audience: config.clientId,
        issuer: "https://api.epicgames.dev/auth/v1/oauth", clockTolerance: 5,
        requiredClaims: ["sub", "iat", "exp", "pfpid", "pfdid", "pfsid"] }));
    } catch (e) {
      console.warn("EOS identity verification failed", { code: e.code, claim: e.claim, reason: e.reason });
      if (["ERR_JWKS_TIMEOUT", "ERR_JWKS_FETCH_FAILED"].includes(e.code)) throw e;
      throw Object.assign(new Error("Your EOS identity could not be verified. Sign in again."), { name: "UNAUTHORIZED", expected: true });
    }
    if (typeof payload.iat !== "number" || payload.iat > now() + 5 || payload.sub !== hostId
        || payload.pfpid !== config.productId || payload.pfdid !== config.deploymentId || payload.pfsid !== config.sandboxId)
      throw Object.assign(new Error("Use your Rushline EOS connection to host."), { name: "UNAUTHORIZED", expected: true });
  };
}
