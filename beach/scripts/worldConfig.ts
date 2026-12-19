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
  const bytes = readFileSync("public/" + path);
  const source = extension === ".js"
    ? Buffer.concat([readFileSync("src/engine/shoreLink.js","utf8").replace("export async function","async function"),"\n"].map(s=>Buffer.from(s)).concat(bytes))
    : bytes;
  const key = createHash("sha256").update(source).digest("hex").slice(0, 16);
  const sri = "sha256-" + createHash("sha256").update(source).digest("base64");
  return {source, path, sri, fileName: "assets/" + stem + "-" + key + extension};
}

// The two worlds share one loader, one early optical link and the same
// fallback rules. Only the coast has a compressed initial condition.
export function worldConfig(name: string, port: number) {
  const module = asset("softspace_" + name, ".wasm");
  const arrival = name === "beach" ? asset("arrival", ".tide") : null;
  const worker = asset("softspace-beach-sim-worker", ".js");
  const shared = asset("softspace_beach_shared", ".wasm");
  const renderer = asset("softspace-beach-worker",".js");
  const vessel = asset("softspace-vessel12-worker",".js");
  const assets = [module,shared,worker,renderer,vessel,...(arrival?[arrival]:[])];
  return defineConfig(({command}) => {
    const path = (a: typeof module) => "./" + (command === "build" ? a.fileName : a.path);
    return {
      base: "./",
      define: {
        "import.meta.env.VITE_VESSEL_WORKER": JSON.stringify(path(vessel)),
        "import.meta.env.VITE_SHARED_PROGRAM": JSON.stringify(path(shared)),
        "import.meta.env.VITE_SHARED_PROGRAM_SRI": JSON.stringify(shared.sri),
        "import.meta.env.VITE_RENDER_WORKER": JSON.stringify(path(renderer)),
        "import.meta.env.VITE_COAST_WORKER": JSON.stringify(path(worker)),
        "import.meta.env.VITE_PROGRAM": JSON.stringify(path(module)),
        "import.meta.env.VITE_PROGRAM_SRI": JSON.stringify(module.sri),
        "import.meta.env.VITE_ARRIVAL": JSON.stringify(arrival && path(arrival)),
        "import.meta.env.VITE_ARRIVAL_SRI": JSON.stringify(arrival && arrival.sri),
      },
      plugins: [{
        name: "world-startup",
        configureServer(server) {
          server.middlewares.use((req,res,next)=>{
            const file=assets.find(a=>a.path.endsWith(".js") && req.url==="/"+a.path);
            if(!file)return next();
            res.setHeader("Content-Type","text/javascript");
            res.end(file.source);
          });
        },
        generateBundle() {
          for (const {source, fileName} of assets) this.emitFile({type: "asset", fileName, source});
        },
        transformIndexHtml: {
          order: "post",
          async handler(html, context) {
            if (arrival) html = html.replace('"AQ_COAST_SRI"', JSON.stringify(arrival.sri));
            if (command !== "build") return html;
            for (const a of assets) html = html.replace("./" + a.path, path(a));
            const start = readFileSync("src/engine/plateGL.ts", "utf8").replace(/^export /gm, "");
            // Compile the exact three fragments embedded in the native module.
            // The contact and first-hit equations also serve native touch.
            const source = JSON.stringify(["plate.frag", "drop.inc", "cast.inc"]
              .map(part => readFileSync("native/" + part, "utf8")).join(""));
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
