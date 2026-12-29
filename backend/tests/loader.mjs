import { fileURLToPath, pathToFileURL } from "node:url";
import path from "node:path";
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
export async function resolve(specifier, context, next) {
  if (specifier.startsWith("@/")) {
    const base = path.join(root, specifier.slice(2));
    return next(pathToFileURL(base + ".ts").href, context);
  }
  try { return await next(specifier, context); }
  catch (e) {
    if (specifier.startsWith(".") && !/\.[a-z]+$/.test(specifier)) return next(specifier + ".ts", context);
    if (!specifier.startsWith(".") && !specifier.startsWith("node:") && !/\.[a-z]+$/.test(specifier)) {
      try { return await next(specifier + ".js", context); } catch {}
    }
    throw e;
  }
}
