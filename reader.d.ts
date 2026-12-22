// Generated from the ZX01 image descriptor table.
export interface ReadOptions {
  allowControls?: boolean;
  onNumber?: (arg0: string, arg1: boolean) => any;
  onObject?: (arg0: [string, any][]) => any;
  literals?: string[];
  onLiteral?: (arg0: string) => any;
}

export declare function read(
  arg0: string,
  arg1?: ReadOptions
): { ok: boolean; code: string; offset: number; value: any };
