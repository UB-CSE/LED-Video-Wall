export function normalizeResourcePath(filepath: string): string {
    return filepath.trim().replace(/^\/?images\//, "").replace(/^\//, "");
}

export function resourceURL(filepath: string): string {
    const encoded = normalizeResourcePath(filepath).split("/").map((part) => encodeURIComponent(part)).join("/");
    return `/api/resources/${encoded}`;
}

export const VIDEO_PREVIEW_TIME_S = 0.1;
