import { zx_json_is_object, zx_json_copy_object, zx_json_merge_object } from "./json.c";

export function isObject(value: unknown): value is Record<string, unknown> {
  return zx_json_is_object(value) as boolean;
}

export const copyObject = zx_json_copy_object as (
  value: Record<string, unknown>
) => Record<string, unknown>;

// Keep fields introduced by newer peers when updating known fields locally.
export const mergeObject = zx_json_merge_object as (
  before: Record<string, unknown>,
  patch: Record<string, unknown>
) => Record<string, unknown>;
