import { defineConfig } from "vitest/config";
import { cloudflareTest } from "@cloudflare/vitest-pool-workers";

export default defineConfig({
  plugins: [
    cloudflareTest({
      wrangler: { configPath: "./wrangler.toml" },
      // HOCKEYTECH_KEY is a Worker secret in production; tests only ever see this dummy value.
      miniflare: { bindings: { HOCKEYTECH_KEY: "test-key-not-real" } },
    }),
  ],
  test: {
    include: ["test/**/*.test.ts"],
  },
});
