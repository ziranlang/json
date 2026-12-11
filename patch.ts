import { zx_json_merge_patch } from "./json.c";

// RFC 7396 merge patch, including null removal and whole-array replacement.
export const mergePatch = zx_json_merge_patch as (
  before: unknown,
  patch: unknown
) => unknown;
