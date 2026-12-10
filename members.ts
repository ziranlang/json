import { native } from "ziran/host";

export interface JsonMember {
  name: string;
  text: string;
}

/** Validate a JSON object and retain its exact value spellings, field order
 * and duplicate members. */
export const objectMembers: (text: string) => JsonMember[] | undefined =
  native("json.objectMembers");

export const memberText: (members: JsonMember[], name: string) => string | undefined =
  native("json.memberText");
