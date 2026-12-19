import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { defineConfig, transformWithEsbuild } from "vite";

const headers = {
  "Cross-Origin-Opener-Policy": "same-origin",
  "Cross-Origin-Embedder-Policy": "require-corp",
  "Cross-Origin-Resource-Policy": "same-origin",
};

function asset(stem: string, extension: string) {
  const path = "space/" + stem + extension;
  const source = readFileSync("public/" + path);
  const key = createHash("sha256").update(source).digest("hex").slice(0, 16);
  const sri = "sha256-" + createHash("sha256").update(source).digest("base64");
  return {source, path, sri, fileName: "assets/" + stem + "-" + key + extension};
}

// The two worlds share one loader, one early optical link and the same
// fallback rules. Only the coast has a compressed initial condition.
export function worldConfig(name: string, port: number) {
  const module = asset("softspace_" + name, ".wasm");
  const arrival = name === "beach" ? asset("arrival", ".key.gz") : null;
  const lane = asset("softspace-brot-worker", ".js");
  const assets = arrival ? [module, arrival, lane] : [module, lane];
  return defineConfig(({command}) => {
    const path = (a: typeof module) => "./" + (command === "build" ? a.fileName : a.path);
    return {
      base: "./",
      define: {
        "import.meta.env.VITE_BROT_LANE": JSON.stringify(path(lane)),
        "import.meta.env.VITE_PROGRAM": JSON.stringify(path(module)),
        "import.meta.env.VITE_PROGRAM_SRI": JSON.stringify(module.sri),
        "import.meta.env.VITE_ARRIVAL": JSON.stringify(arrival && path(arrival)),
        "import.meta.env.VITE_ARRIVAL_SRI": JSON.stringify(arrival && arrival.sri),
      },
      plugins: [{
        name: "world-startup",
        generateBundle() {
          for (const {source, fileName} of assets) this.emitFile({type: "asset", fileName, source});
        },
        transformIndexHtml: {
          order: "post",
          async handler(html, context) {
            if (command !== "build") return html;
            for (const a of assets) html = html.replace("./" + a.path, path(a));
            const start = readFileSync("src/engine/plateGL.ts", "utf8").replace(/^export /gm, "");
            const source = JSON.stringify(readFileSync("native/plate.frag", "utf8"));
            const call = 'startOptics(document.getElementById("' + name + '-viewport"),' + source + ');';
            const script = await transformWithEsbuild(start + "\n" + call, "plateGL.ts", {
              format: "iife", target: "es2022", minify: true, sourcemap: false,
            });
            // A parser script must not wait for a second trip for styles.
            const sheet = html.match(/<link rel="stylesheet"[^>]*href="\.\/(assets\/[^"]+\.css)"[^>]*>/);
            const file = sheet && context.bundle?.[sheet[1]];
            if (!sheet || file?.type !== "asset" || !html.includes("</canvas>"))
              throw Error("Missing world canvas or style");
            const css = String(file.source).replaceAll("url(../fonts/", "url(./fonts/");
            const begin = script.code.replace(/<\/script/gi, "<\\/script");
            return html.replace(sheet[0], () => "<style>" + css + "</style>")
              .replace("</canvas>", () => "</canvas><script>" + begin + "</script>");
          },
        },
      }],
      build: {target: "es2022", outDir: "dist", assetsInlineLimit: 0, sourcemap: false},
      server: {port, strictPort: false, headers},
      preview: {port: port-1000, strictPort: false, headers},
    };
  });
}
