import { native } from "ziran/host";

const isRecord: (value: unknown) => boolean = native("json.isObject");

export function isObject(value: unknown): value is Record<string, unknown> {
  return isRecord(value);
}

export const copyObject: (value: Record<string, unknown>) => Record<string, unknown> =
  native("json.copyObject");

// Keep fields introduced by newer peers when updating known fields locally.
export const mergeObject: (
  before: Record<string, unknown>,
  patch: Record<string, unknown>
) => Record<string, unknown> = native("json.mergeObject");
