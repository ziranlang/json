export declare function zx_json_is_object(value: unknown): boolean;

export declare function zx_json_copy_object(value: Record<string, unknown>): unknown;

export declare function zx_json_merge_object(
  before: Record<string, unknown>,
  patch: Record<string, unknown>
): unknown;

export declare function zx_json_merge_patch(before: unknown, patch: unknown): unknown;

export declare function zx_json_object_members(text: string): unknown;

export declare function zx_json_member_text(members: unknown, wanted: string): unknown;
