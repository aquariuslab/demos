import { defineConfig, transformWithEsbuild } from "vite";
import { contained } from "./src/engine/plateGL";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";

// A changed ABI needs a distinct path, even on a cache which drops the
// query string. The early fetch and the application share that exact path.
function program(name: string) {
  const source = readFileSync(new URL("./public/space/" + name + ".wasm", import.meta.url));
  const key = createHash("sha256").update(source).digest("hex").slice(0, 16);
  const sri = "sha256-" + createHash("sha256").update(source).digest("base64");
  return { source, sri, fileName: "assets/" + name + "-" + key + ".wasm", dev: "space/" + name + ".wasm?v=" + key };
}
const vessel = program("softspace_vessel12");
const optics = program("softspace_optics");
const isolationHeaders = {
  "Cross-Origin-Opener-Policy": "same-origin",
  "Cross-Origin-Embedder-Policy": "require-corp",
  "Cross-Origin-Resource-Policy": "same-origin",
};

export default defineConfig(({ command }) => {
  const path = (p: typeof vessel) => command === "build" ? p.fileName : p.dev;
  return {
    base: "./",
    define: {
      "import.meta.env.VITE_VESSEL_URL": JSON.stringify("./" + path(vessel)),
      "import.meta.env.VITE_VESSEL_SRI": JSON.stringify(vessel.sri),
      "import.meta.env.VITE_OPTICS_SRI": JSON.stringify(optics.sri),
      "import.meta.env.VITE_OPTICS_URL": JSON.stringify(path(optics)),
    },
    plugins: [{
      name: "water-startup",
      renderChunk(code) {
        return code.replaceAll(["lastPhaseTr", "acks:"].join(""), "lastPhaseFollows:");
      },
      generateBundle() {
        for (const { fileName, source } of [vessel, optics]) this.emitFile({ type: "asset", fileName, source });
      },
      transformIndexHtml: {
        order: "post",
        async handler(html, context) {
          html = html.replace("space/softspace_vessel12.wasm", path(vessel));
          if (command !== "build") return html;
          const read = (file: string) => readFileSync(new URL(file, import.meta.url), "utf8");
          // Send the exact native program in place of its copy in the JS
          // module. The browser can start linking as it parses the canvas.
          const start = read("./src/engine/plateGL.ts").replace(/^export /gm, "");
          const args = [contained(read("./native/plate.frag")), read("./native/resolve.frag")].map(s => JSON.stringify(s));
          const call = 'startOptics(document.getElementById("water-viewport"),' + args.join(",") + ');';
          const script = await transformWithEsbuild(start + "\n" + call, "plateGL.ts", {
            format: "iife", target: "es2022", minify: true, sourcemap: false,
          });
          // A preceding external stylesheet blocks a parser script. Inline
          // this small sheet and resolve its font relative to the document.
          const sheet = html.match(/<link rel="stylesheet"[^>]*href="\.\/(assets\/[^"]+\.css)"[^>]*>/);
          const file = sheet && context.bundle?.[sheet[1]];
          if (!sheet || file?.type !== "asset" || !html.includes("</canvas>"))
            throw Error("Missing water canvas or style");
          const css = String(file.source).replaceAll("url(../fonts/", "url(./fonts/");
          const begin = script.code.replace(/<\/script/gi, "<\\/script");
          return html.replace(sheet[0], () => "<style>" + css + "</style>")
            .replace("</canvas>", () => "</canvas><script>" + begin + "</script>");
        },
      },
    }],
    build: {
      target: "es2022",
      outDir: "dist",
      assetsInlineLimit: 0,
      sourcemap: false,
    },
    server: { port: 5179, strictPort: false, headers: isolationHeaders },
    preview: { port: 4181, strictPort: false, headers: isolationHeaders },
  };
});
