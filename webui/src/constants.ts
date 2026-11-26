export const CONFIG_NAME = "config.json";
export const GADGET_NAME = "libsecmon.so";
export const GADGET_CONFIG_NAME = "libsecmon.config.so";

export const DEFAULT_GADGET_CONFIG = {
  interaction: {
    type: "listen",
    address: "127.0.0.1",
    port: 27042,
    on_load: "resume",
  },
} as const;

export const GADGET_PRESETS = {
  listenLocal: DEFAULT_GADGET_CONFIG,
  listenAll: {
    interaction: {
      type: "listen",
      address: "0.0.0.0",
      port: 27042,
      on_load: "resume",
    },
  },
} as const;

export function scriptPreset(runtimeDir: string) {
  return {
    interaction: {
      type: "script" as const,
      path: `${runtimeDir}/on.js`,
      on_change: "reload" as const,
    },
  };
}
