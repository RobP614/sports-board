// Worker bindings (mirrors [vars] in wrangler.toml, plus secrets set with `wrangler secret put`).
declare namespace Cloudflare {
  interface Env {
    FW_BETA_VERSION: string;
    FW_STABLE_VERSION: string;
    FW_REPO: string;
    FW_BETA_SHA256: string;
    FW_STABLE_SHA256: string;
    ALLOW_MOCK: string;
    /** Secret (not a var): HockeyTech feed key. Tests bind the dummy "test-key-not-real" in vitest.config.ts. */
    HOCKEYTECH_KEY: string;
  }
}

declare module "*.html" {
  const content: string;
  export default content;
}
