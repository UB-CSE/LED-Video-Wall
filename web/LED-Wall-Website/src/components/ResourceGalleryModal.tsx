import {useCallback, useEffect, useRef, useState} from "react";
import {Check, Film, ImagePlus, RefreshCw, Upload, X} from "lucide-react";
import {normalizeResourcePath, resourceURL, VIDEO_PREVIEW_TIME_S} from "../resources.ts";

export type ResourceKind = "image" | "video";

export interface ResourceGalleryModalProps {
    kind: ResourceKind;
    open: boolean;
    onClose: () => void;
    onSelect?: (filepath: string) => void;
}

type ResourceKindConfig = {
    noun: string;
    listURL: string;
    uploadURL: string;
    accept: string;
    listKey: string;
};

const RESOURCE_KINDS: Record<ResourceKind, ResourceKindConfig> = {
    image: {
        noun: "image",
        listURL: "/api/list-images",
        uploadURL: "/api/upload-image",
        accept: "image/*",
        listKey: "images",
    },
    video: {
        noun: "video",
        listURL: "/api/list-videos",
        uploadURL: "/api/upload-video",
        accept: "video/mp4,video/webm,.mp4,.m4v,.webm",
        listKey: "videos",
    },
};

function capitalize(value: string): string {
    return value.charAt(0).toUpperCase() + value.slice(1);
}

function extractResourceNames(payload: unknown, config: ResourceKindConfig): string[] {
    const values = Array.isArray(payload)
        ? payload
        : typeof payload === "object" && payload !== null && Array.isArray((payload as Record<string, unknown>)[config.listKey])
            ? (payload as Record<string, unknown[]>)[config.listKey]
            : null;

    if (!values) throw new Error(`The ${config.noun} list response did not contain a ${config.listKey} array.`);

    const names = values.flatMap((entry): string[] => {
        if (typeof entry === "string") return [entry];
        if (typeof entry !== "object" || entry === null) return [];
        const record = entry as Record<string, unknown>;
        const filepath = record.filepath ?? record.filename ?? record.name;
        return typeof filepath === "string" ? [filepath] : [];
    });

    return [...new Set(names.map(normalizeResourcePath).filter(Boolean))];
}

function getRandomFilename(file: File): string {
    const extension = file.name.match(/\.[a-zA-Z0-9]{1,12}$/)?.[0].toLowerCase() ?? "";
    const randomId = typeof crypto.randomUUID === "function"
        ? crypto.randomUUID()
        : Array.from(crypto.getRandomValues(new Uint8Array(16)), (value) => value.toString(16).padStart(2, "0")).join("");
    return `${randomId}${extension}`;
}

/**
 * A still preview of a video's first frame. Only metadata and the first frame
 * are loaded; the video never plays.
 */
export function VideoThumbnail({filepath}: { filepath: string }) {
    // Remember which file failed, so choosing another file retries.
    const [failedFilepath, setFailedFilepath] = useState<string | null>(null);

    if (failedFilepath === filepath) {
        return (
            <span className="video-thumbnail-fallback" title="Preview unavailable">
                <Film size={28}/>
            </span>
        );
    }

    return (
        <video
            // The media fragment makes browsers show a frame instead of a blank poster.
            src={`${resourceURL(filepath)}#t=${VIDEO_PREVIEW_TIME_S}`}
            preload="metadata"
            muted
            playsInline
            disablePictureInPicture
            tabIndex={-1}
            onError={() => setFailedFilepath(filepath)}
        />
    );
}

export default function ResourceGalleryModal({kind, open, onClose, onSelect}: ResourceGalleryModalProps) {
    const config = RESOURCE_KINDS[kind];
    const {noun} = config;
    const [resources, setResources] = useState<string[]>([]);
    const [selectedResource, setSelectedResource] = useState<string | null>(null);
    const [loading, setLoading] = useState(false);
    const [uploading, setUploading] = useState(false);
    const [error, setError] = useState<string | null>(null);
    const [warning, setWarning] = useState<string | null>(null);
    const fileInputRef = useRef<HTMLInputElement>(null);

    const fetchResourceNames = useCallback(async (): Promise<string[]> => {
        const response = await fetch(config.listURL);
        if (!response.ok) throw new Error(`Could not load ${noun}s (${response.status}).`);
        const payload: unknown = await response.json();
        if (typeof payload === "object" && payload !== null && (payload as {success?: unknown}).success === false) {
            const message = (payload as {message?: unknown; error?: unknown}).message ?? (payload as {error?: unknown}).error;
            throw new Error(typeof message === "string" ? message : `The server could not list ${noun}s.`);
        }
        // The server responds with null when the directory is empty.
        return payload === null ? [] : extractResourceNames(payload, config);
    }, [config, noun]);

    const loadResources = useCallback(async () => {
        setLoading(true);
        setError(null);
        setWarning(null);
        try {
            const nextResources = await fetchResourceNames();
            setResources(nextResources);
            setSelectedResource((current) => current && nextResources.includes(current) ? current : null);
        } catch (loadError) {
            setError(loadError instanceof Error ? loadError.message : `Could not load ${noun}s.`);
        } finally {
            setLoading(false);
        }
    }, [fetchResourceNames, noun]);

    useEffect(() => {
        if (open) void loadResources();
    }, [open, loadResources]);

    useEffect(() => {
        if (!open) return;
        function handleKeyDown(event: KeyboardEvent) {
            if (event.key === "Escape") onClose();
        }
        window.addEventListener("keydown", handleKeyDown);
        return () => window.removeEventListener("keydown", handleKeyDown);
    }, [open, onClose]);

    async function uploadResource(file: File) {
        setUploading(true);
        setError(null);
        setWarning(null);
        const randomFilename = getRandomFilename(file);
        try {
            const formData = new FormData();
            // The server receives a random filename; the user's original basename is not sent.
            formData.append("file", file, randomFilename);
            const response = await fetch(config.uploadURL, {method: "POST", body: formData});
            let payload: unknown = null;
            try {
                payload = await response.json();
            } catch {
                // A successful 204/empty response is also accepted; the generated filename is known.
            }
            if (!response.ok) {
                const message = typeof payload === "object" && payload !== null
                    ? (payload as {message?: unknown; error?: unknown}).message ?? (payload as {error?: unknown}).error
                    : null;
                throw new Error(typeof message === "string" ? message : `${capitalize(noun)} upload failed (${response.status}).`);
            }
            if (typeof payload === "object" && payload !== null && (payload as {success?: unknown}).success === false) {
                const message = (payload as {message?: unknown; error?: unknown}).message ?? (payload as {error?: unknown}).error;
                throw new Error(typeof message === "string" ? message : `The server could not upload the ${noun}.`);
            }
            const record = typeof payload === "object" && payload !== null ? payload as Record<string, unknown> : {};
            const uploadedFilename = normalizeResourcePath([record.filename, record.name, record.filepath]
                .find((value): value is string => typeof value === "string" && value.length > 0) ?? randomFilename);
            let nextResources: string[];
            try {
                nextResources = await fetchResourceNames();
            } catch {
                throw new Error(`The ${noun} uploaded, but the gallery could not be refreshed.`);
            }
            setResources(nextResources.includes(uploadedFilename) ? nextResources : [...nextResources, uploadedFilename]);
            setSelectedResource(uploadedFilename);
            if (record.duplicate === true) {
                setWarning(`This ${noun} is already in the gallery, so the existing copy has been selected.`);
            }
        } catch (uploadError) {
            setError(uploadError instanceof Error ? uploadError.message : `${capitalize(noun)} upload failed.`);
        } finally {
            setUploading(false);
            if (fileInputRef.current) fileInputRef.current.value = "";
        }
    }

    if (!open) return null;

    const titleId = `${kind}-gallery-title`;

    return (
        <div className="modal-backdrop gallery-modal-backdrop" onMouseDown={(event) => {
            if (event.target === event.currentTarget) onClose();
        }}>
            <section className="modal-dialog image-gallery-dialog" role="dialog" aria-modal="true" aria-labelledby={titleId}>
                <header className="modal-header">
                    <div>
                        <h2 id={titleId}>{capitalize(noun)} gallery</h2>
                        <p>Choose {kind === "image" ? "an" : "a"} {noun} from the server or upload a new one.</p>
                    </div>
                    <button className="icon-button modal-close-button" type="button" onClick={onClose} aria-label={`Close ${noun} gallery`}>
                        <X size={19}/>
                    </button>
                </header>

                <div className="gallery-toolbar">
                    <button className="secondary-button" type="button" onClick={() => fileInputRef.current?.click()} disabled={uploading}>
                        <Upload size={16}/>
                        {uploading ? "Uploading…" : `Upload ${noun}`}
                    </button>
                    <button className="secondary-button" type="button" onClick={() => void loadResources()} disabled={loading || uploading}>
                        <RefreshCw size={15}/>
                        Refresh
                    </button>
                    <input
                        ref={fileInputRef}
                        className="visually-hidden"
                        type="file"
                        accept={config.accept}
                        onChange={(event) => {
                            const file = event.target.files?.[0];
                            if (file) void uploadResource(file);
                        }}
                    />
                </div>

                {error && <p className="modal-error" role="alert">{error}</p>}
                {warning && <p className="modal-warning" role="status">{warning}</p>}
                <div className="image-gallery-grid" aria-busy={loading || uploading}>
                    {loading ? (
                        <p className="empty-state gallery-empty">Loading {noun}s…</p>
                    ) : resources.length === 0 ? (
                        <p className="empty-state gallery-empty">No {noun}s found. Upload {kind === "image" ? "an" : "a"} {noun} to get started.</p>
                    ) : resources.map((filepath, index) => (
                        <button
                            className={`image-gallery-item${selectedResource === filepath ? " image-gallery-item-selected" : ""}`}
                            type="button"
                            key={filepath}
                            onClick={() => setSelectedResource(filepath)}
                            aria-pressed={selectedResource === filepath}
                            aria-label={`${capitalize(noun)} ${index + 1}`}
                        >
                            <span className="image-gallery-thumbnail">
                                {kind === "video"
                                    ? <VideoThumbnail filepath={filepath}/>
                                    : <img src={resourceURL(filepath)} alt="" loading="lazy"/>}
                                {selectedResource === filepath && <span className="image-gallery-check"><Check size={15}/></span>}
                            </span>
                        </button>
                    ))}
                </div>

                <footer className="modal-footer">
                    <span className="modal-footer-note">{resources.length} {noun}{resources.length === 1 ? "" : "s"}</span>
                    <button className="secondary-button" type="button" onClick={onClose}>Cancel</button>
                    {onSelect && (
                        <button className="primary-button" type="button" disabled={!selectedResource || loading || uploading} onClick={() => {
                            if (selectedResource) onSelect(selectedResource);
                        }}>
                            {kind === "video" ? <Film size={16}/> : <ImagePlus size={16}/>}
                            Use selected {noun}
                        </button>
                    )}
                </footer>
            </section>
        </div>
    );
}
