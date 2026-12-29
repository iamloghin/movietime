export async function resolve(specifier, context, next) {
  try { return await next(specifier, context); }
  catch (e) {
    if (specifier.startsWith(".") && !/\.[a-z]+$/.test(specifier)) return next(specifier + ".ts", context);
    if (!specifier.startsWith(".") && !specifier.startsWith("node:") && !/\.[a-z]+$/.test(specifier)) {
      try { return await next(specifier + ".js", context); } catch {}
    }
    throw e;
  }
}
