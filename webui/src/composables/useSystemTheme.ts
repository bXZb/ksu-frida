import { onBeforeUnmount, onMounted, ref, watchEffect } from "vue";
import { exec } from "kernelsu";

function applyTheme(dark: boolean): void {
  document.documentElement.classList.toggle("dark", dark);
  document.documentElement.classList.toggle("light", !dark);
  document.documentElement.style.colorScheme = dark ? "dark" : "light";
}

function fromMedia(): boolean {
  return window.matchMedia("(prefers-color-scheme: dark)").matches;
}

async function phoneDark(): Promise<boolean | null> {
  try {
    const result = await exec("cmd uimode night");
    const text = `${result.stdout}\n${result.stderr}`.toLowerCase();
    const dark = /\byes\b|enabled/.test(text);
    const light = /\bno\b|disabled/.test(text);
    if (dark && !light) return true;
    if (light && !dark) return false;
  } catch {
    /* Preview without the KernelSU bridge. */
  }
  return null;
}

/** Follow the phone night mode. WebView `prefers-color-scheme` is only the first paint. */
export function useSystemTheme() {
  const isDark = ref(fromMedia());

  watchEffect(() => {
    applyTheme(isDark.value);
  });

  async function refresh(): Promise<void> {
    const phone = await phoneDark();
    isDark.value = phone === null ? fromMedia() : phone;
  }

  const media = window.matchMedia("(prefers-color-scheme: dark)");
  const onMedia = () => {
    void refresh();
  };
  const onVisible = () => {
    if (!document.hidden) void refresh();
  };

  onMounted(() => {
    media.addEventListener("change", onMedia);
    document.addEventListener("visibilitychange", onVisible);
    void refresh();
  });

  onBeforeUnmount(() => {
    media.removeEventListener("change", onMedia);
    document.removeEventListener("visibilitychange", onVisible);
  });

  return { isDark };
}
