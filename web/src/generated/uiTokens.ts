// 由 firmware/tools/generate_ui_tokens.py 自动生成，请勿手工修改。
export type ThemeKind = 'light' | 'dark';
export type AppearanceMode = 'auto' | 'light' | 'dark';

export interface UiRect {
  x: number;
  y: number;
  w: number;
  h: number;
  r: number;
}

export interface UiPalette {
  canvas: string;
  card: string;
  cardMuted: string;
  textPrimary: string;
  textSecondary: string;
  accent: string;
  warm: string;
  cloud: string;
  cloudShadow: string;
  rain: string;
  snow: string;
  ok: string;
  warn: string;
}

export const UI_CANVAS = {
  "width": 480,
  "height": 320,
  "paddingX": 14,
  "paddingBottom": 12,
  "gap": 12
} as const;

export const UI_RECTS: Record<string, UiRect> = {
  "topBar": {
    "x": 14,
    "y": 8,
    "w": 452,
    "h": 22,
    "r": 0
  },
  "clockCard": {
    "x": 14,
    "y": 38,
    "w": 276,
    "h": 196,
    "r": 16
  },
  "weatherCard": {
    "x": 302,
    "y": 38,
    "w": 164,
    "h": 196,
    "r": 16
  },
  "indoorCard": {
    "x": 14,
    "y": 246,
    "w": 170,
    "h": 62,
    "r": 12
  },
  "forecastCard": {
    "x": 196,
    "y": 246,
    "w": 270,
    "h": 62,
    "r": 12
  }
};

export const UI_PALETTES: Record<ThemeKind, UiPalette> = {
  "light": {
    "canvas": "#F2F4F8",
    "card": "#FFFFFF",
    "cardMuted": "#E8EDF5",
    "textPrimary": "#141C24",
    "textSecondary": "#5C6B7A",
    "accent": "#1D6EF2",
    "warm": "#E8890C",
    "cloud": "#94A3B8",
    "cloudShadow": "#CBD5E1",
    "rain": "#2563EB",
    "snow": "#60A5FA",
    "ok": "#157347",
    "warn": "#9A5B13"
  },
  "dark": {
    "canvas": "#0F141A",
    "card": "#1A222C",
    "cardMuted": "#242F3D",
    "textPrimary": "#EEF2F6",
    "textSecondary": "#94A3B8",
    "accent": "#60A5FA",
    "warm": "#F5B041",
    "cloud": "#CBD5E1",
    "cloudShadow": "#64748B",
    "rain": "#60A5FA",
    "snow": "#E0F2FE",
    "ok": "#4ADE80",
    "warn": "#FBBF24"
  }
};

export const UI_DEFAULTS = {
  "appearanceMode": "auto",
  "lightStartMinutes": 420,
  "darkStartMinutes": 1140,
  "fallbackTheme": "dark",
  "autoBrightness": true,
  "dayBrightness": 1000,
  "nightBrightness": 260,
  "minBrightness": 40,
  "maxBrightness": 1023,
  "showSeconds": true,
  "use24Hour": true
} as const;
