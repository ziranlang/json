import { zx_json_object_members, zx_json_member_text } from "./json.c";

export interface JsonMember {
  name: string;
  text: string;
}

/** Validate a JSON object and retain its exact value spellings, field order
 * and duplicate members. */
export const objectMembers = zx_json_object_members as (
  text: string
) => JsonMember[] | undefined;

export const memberText = zx_json_member_text as (
  members: JsonMember[],
  name: string
) => string | undefined;
