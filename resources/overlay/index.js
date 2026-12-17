// Overlay state is managed by the server API at /state/overlay.json.
// Writing a second shadow file under public/overlay causes state drift between
// the browser overlay and the real runtime state, so this shim intentionally stays inert.
console.info("ℹ️ Overlay state is served by the server API at /state/overlay.json.");