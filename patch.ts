import { native } from "ziran/host";

// RFC 7396 merge patch, including null removal and whole-array replacement.
export const mergePatch: (before: unknown, patch: unknown) => unknown =
  native("json.mergePatch");
