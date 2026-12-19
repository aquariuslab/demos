/// <reference types="vite/client" />
type RequestTag = HTMLScriptElement & { requests?: Map<string, Promise<Response | null>> };

// Consume a stream only if the document and this module name the same
// immutable asset. Never compile an unverified alternate during rollout.
export async function readAsset(path: string, alternate: string, integrity: string): Promise<Response> {
  const url = new URL(path, document.baseURI).href;
  const tag = document.querySelector<RequestTag>("#world-files");
  const request = tag?.requests?.get(url);
  tag?.requests?.delete(url);
  const response = await (request ?? fetch(url,{integrity}).catch(() => null));
  if (response?.ok) return response;
  for (const delay of [0, 250, 1000, 3000]) {
    if (delay) await new Promise(resolve => setTimeout(resolve, delay));
    try {
      const res = await fetch(delay ? url : new URL(alternate, document.baseURI), {
        cache: "no-store", integrity
      });
      if (res.ok) return res;
    } catch { /* Retry the immutable asset if the alternate is from another build. */ }
  }
  throw Error("Could not load the matching world asset");
}

export async function compileProgram(alternate: string, shared=false) {
  const res = shared
    ? await readAsset(import.meta.env.VITE_SHARED_PROGRAM,"space/softspace_beach_shared.wasm",import.meta.env.VITE_SHARED_PROGRAM_SRI)
    : await readAsset(import.meta.env.VITE_PROGRAM, alternate, import.meta.env.VITE_PROGRAM_SRI);
  const stream = typeof WebAssembly.compileStreaming === "function"
    && res.headers.get("Content-Type")?.split(";")[0].trim() === "application/wasm";
  const compiling = stream ? WebAssembly.compileStreaming(res.clone()).catch(() => null) : null;
  const bytes = await res.arrayBuffer();
  const mod = await compiling ?? await WebAssembly.compile(bytes);
  return {mod, bytes};
}
