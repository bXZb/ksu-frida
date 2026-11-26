import { exec, getPackagesInfo, listPackages, moduleInfo, pm } from "kernelsu";

export { exec };
export { toast } from "vue-sonner";

export interface PackageLabel {
  packageName: string;
  appLabel?: string;
  error?: string;
}

export function shellQuote(value: string): string {
  return `'${String(value).replace(/'/g, `'\\''`)}'`;
}

export function listInstalledPackages(type: "user" | "system" | "all"): string[] {
  if (pm.support) return pm.listPackages(type);
  return listPackages(type);
}

export function packageInfos(names: string[]): PackageLabel[] {
  const rows = pm.support ? pm.getPackagesInfo(names) : getPackagesInfo(names);
  return rows as PackageLabel[];
}

export function readModuleDir(): string {
  try {
    const parsed: unknown = JSON.parse(moduleInfo());
    if (parsed !== null && typeof parsed === "object" && "moduleDir" in parsed) {
      const dir = (parsed as { moduleDir?: unknown }).moduleDir;
      if (typeof dir === "string") return dir;
    }
  } catch {
    /* Preview without the KernelSU bridge. */
  }
  return "";
}
