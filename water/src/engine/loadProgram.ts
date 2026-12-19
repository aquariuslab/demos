type VesselRequest = HTMLScriptElement & { request?: Promise<Response | null> };

// Keep the immutable request and streaming compiler on the fast path.
// A different edge may still serve the previous manifest during a rollout.
// Only the exact module for this script can use the second path.
export async function loadProgram(url: string, copy: string, integrity: string): Promise<Response> {
  try {
    // Consume the document's actual response stream exactly once. A
    // preload hint alone can cause two requests under WebKit revalidation.
    const tag = document.querySelector<VesselRequest>("#vessel-program");
    let pending: Promise<Response | null> | undefined;
    if (tag?.dataset.src && new URL(tag.dataset.src, document.baseURI).href === new URL(url, document.baseURI).href) {
      pending = tag.request;
      delete tag.request;
    }
    const response = await (pending ?? fetch(url));
    if (response?.ok) return response;
  } catch { /* Retry a network interruption through the other route. */ }

  for (const delay of [0, 250, 1000, 3000]) {
    if (delay) await new Promise(resolve => setTimeout(resolve, delay));
    try {
      // Fetch checks SHA-256 before making any fallback bytes available
      // to the compiler. Never bind a different generation of the ABI.
      const response = await fetch(delay ? url : copy, { cache: "no-store", integrity });
      if (response.ok) return response;
    } catch { /* Allow the immutable route to finish propagating. */ }
  }
  throw new Error("The matching water program could not be loaded");
}
