import {createElement, useCallback, useEffect, useLayoutEffect, useRef, useState} from "react";
import {flushSync} from "react-dom";
import {createRoot} from "react-dom/client";
import type {LucideIcon} from "lucide-react";
import {Group, Image as KonvaImage, Layer, Rect, Shape, Stage, Text, Transformer} from "react-konva";
import type {Stage as KonvaStage} from "konva/lib/Stage";
import type {Transformer as KonvaTransformer} from "konva/lib/shapes/Transformer";
import type {Node as KonvaNode} from "konva/lib/Node";
import type {Image as KonvaImageNode} from "konva/lib/shapes/Image";
import type {Rect as KonvaRectNode} from "konva/lib/shapes/Rect";
import type {Text as KonvaTextNode} from "konva/lib/shapes/Text";
import type {KonvaEventObject} from "konva/lib/Node";
import type {Context as KonvaContext} from "konva/lib/Context";
import type {Shape as KonvaShapeNode} from "konva/lib/Shape";
import {
    type CanvasElement,
    type ImageCanvasElement,
    type Location,
    type RTMPCanvasElement,
    type Size,
    type TextCanvasElement,
    type VideoCanvasElement,
    useVideoWall
} from "../context/VideoWallContext.tsx";
import {VIDEO_PREVIEW_TIME_S} from "../resources.ts";
import {elementIcon} from "../elementIcons.ts";

const ZOOM_TO_FIT_FILL = 0.9;

type PanState = {
    startX: number;
    startY: number;
    stageX: number;
    stageY: number;
};

type ImageElementProps = {
    element: ImageCanvasElement;
    x: number;
    y: number;
    onSelect: () => void;
    onDragEnd: (node: KonvaNode) => void;
    onTransformEnd: (node: KonvaNode, afterReset?: (size: Size) => void) => void;
    registerNode: (element: CanvasElement, node: KonvaNode | null) => void;
};

function getImageURL(filepath: string): string {
    const normalized = filepath.replace(/^\/+/, "");
    const encoded = normalized.split("/").map((segment) => encodeURIComponent(segment)).join("/");
    return `/api/resources/${encoded}`;
}

function getContainedImageSize(imageWidth: number, imageHeight: number, box: Size): Size {
    if (imageWidth <= 0 || imageHeight <= 0 || box.width <= 0 || box.height <= 0) {
        return {width: 0, height: 0};
    }

    const scale = Math.min(box.width / imageWidth, box.height / imageHeight);
    return {
        width: imageWidth * scale,
        height: imageHeight * scale,
    };
}

function CanvasImageElement({element, x, y, onSelect, onDragEnd, onTransformEnd, registerNode}: ImageElementProps) {
    const [image, setImage] = useState<HTMLImageElement | null>(null);
    const boundsRef = useRef<KonvaRectNode>(null);
    const imageRef = useRef<KonvaImageNode>(null);
    const groupRef = useRef<KonvaNode>(null);

    useEffect(() => {
        if (!element.filepath) {
            setImage(null);
            return;
        }

        let active = true;
        const loadedImage = new window.Image();
        loadedImage.onload = () => {
            if (active) setImage(loadedImage);
        };
        loadedImage.onerror = () => {
            if (active) setImage(null);
        };
        loadedImage.src = getImageURL(element.filepath);

        return () => {
            active = false;
            loadedImage.onload = null;
            loadedImage.onerror = null;
        };
    }, [element.filepath]);

    const getRenderedImageSize = (box: Size): Size => {
        if (!image || !element.preserveAspectRatio) return box;
        return getContainedImageSize(image.naturalWidth || image.width, image.naturalHeight || image.height, box);
    };

    const syncImageToBounds = (box: Size) => {
        const imageNode = imageRef.current;
        if (!imageNode || !image) return;

        const renderedSize = getRenderedImageSize(box);
        imageNode.setAttrs({
            x: (box.width - renderedSize.width) / 2,
            y: (box.height - renderedSize.height) / 2,
            width: renderedSize.width,
            height: renderedSize.height,
            image: image,
        });
        imageNode.getLayer()?.batchDraw();
    };

    const syncImageDuringTransform = () => {
        if (!image || !element.preserveAspectRatio) return;
        const group = groupRef.current;
        const imageNode = imageRef.current;
        if (!group || !imageNode) return;

        const scaleX = Math.max(0.0001, Math.abs(group.scaleX()));
        const scaleY = Math.max(0.0001, Math.abs(group.scaleY()));
        const transformedBounds = {
            width: group.width() * scaleX,
            height: group.height() * scaleY,
        };
        const renderedSize = getContainedImageSize(
            image.naturalWidth || image.width,
            image.naturalHeight || image.height,
            transformedBounds,
        );
        // The group itself is scaled by Konva's Transformer. Counter-scale the
        // image's local geometry so the pixels remain uniformly scaled on screen.
        const localSize = {
            width: renderedSize.width / scaleX,
            height: renderedSize.height / scaleY,
        };

        imageNode.setAttrs({
            x: (group.width() - localSize.width) / 2,
            y: (group.height() - localSize.height) / 2,
            width: localSize.width,
            height: localSize.height,
            image: image,
        });
        imageNode.getLayer()?.batchDraw();
    };

    const initialImageSize = getRenderedImageSize(element.size);

    return (
        <Group
            ref={(node) => {
                groupRef.current = node;
                registerNode(element, node);
            }}
            x={x}
            y={y}
            width={element.size.width}
            height={element.size.height}
            offsetX={element.size.width / 2}
            offsetY={element.size.height / 2}
            rotation={-element.rotation}
            draggable
            onClick={onSelect}
            onTap={onSelect}
            onDragStart={onSelect}
            onDragEnd={(event) => onDragEnd(event.target)}
            onTransform={syncImageDuringTransform}
            onTransformEnd={(event) => onTransformEnd(event.target, (size) => {
                boundsRef.current?.size(size);
                syncImageToBounds(size);
            })}
        >
            {/* The transparent rectangle is the element's logical bounds. It remains
                the selection/resize target even when the contained image has margins. */}
            <Rect
                ref={boundsRef}
                x={0}
                y={0}
                width={element.size.width}
                height={element.size.height}
                fill={image ? "rgba(0, 0, 0, 0.001)" : "#ff0000"}
            />
            {image && (
                <KonvaImage
                    ref={imageRef}
                    image={image}
                    x={(element.size.width - initialImageSize.width) / 2}
                    y={(element.size.height - initialImageSize.height) / 2}
                    width={initialImageSize.width}
                    height={initialImageSize.height}
                    listening={false}
                />
            )}
        </Group>
    );
}

const PLACEHOLDER_FILL = "#1b3a5c";
const PLACEHOLDER_BORDER = "#2676c8";
const PLACEHOLDER_ICON = "#a9cdf2";
const PLACEHOLDER_BORDER_WIDTH = 1.5;
const PLACEHOLDER_ICON_FILL = 0.4;

const iconImageCache = new Map<LucideIcon, Promise<HTMLImageElement>>();

// Renders a Lucide icon component to an SVG image that can be drawn on a canvas.
function loadIconImage(icon: LucideIcon): Promise<HTMLImageElement> {
    let load = iconImageCache.get(icon);
    if (load) return load;

    // Rendered after a microtask so it's never inside a React commit, where flushSync isn't allowed.
    load = Promise.resolve().then(() => {
        const container = document.createElement("div");
        const root = createRoot(container);
        flushSync(() => root.render(createElement(icon, {color: PLACEHOLDER_ICON})));
        const svgNode = container.firstElementChild;
        // XMLSerializer adds the SVG namespace, which a standalone SVG image requires.
        const svg = svgNode ? new XMLSerializer().serializeToString(svgNode) : null;
        root.unmount();
        if (!svg) throw new Error("The icon did not render an SVG.");

        const image = new window.Image();
        image.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
        return image.decode().then(() => image);
    });
    // Forget failed loads so they can be retried.
    load.catch(() => iconImageCache.delete(icon));
    iconImageCache.set(icon, load);
    return load;
}

function useElementIconImage(type: string): HTMLImageElement | null {
    const icon = elementIcon(type);
    const [loaded, setLoaded] = useState<{ icon: LucideIcon; image: HTMLImageElement } | null>(null);

    useEffect(() => {
        let active = true;
        loadIconImage(icon)
            .then((image) => {
                if (active) setLoaded({icon, image});
            })
            .catch(() => undefined);
        return () => {
            active = false;
        };
    }, [icon]);

    return loaded?.icon === icon ? loaded.image : null;
}

type Rectangle = Location & Size;

function drawIconPlaceholder(context: KonvaContext, shape: KonvaShapeNode, rect: Rectangle, icon: HTMLImageElement | null) {
    const stageScale = Math.abs(shape.getStage()?.scaleX() ?? 1) || 1;
    const borderWidth = Math.min(PLACEHOLDER_BORDER_WIDTH / stageScale, rect.width / 2, rect.height / 2);

    context.save();

    context.beginPath();
    context.rect(rect.x, rect.y, rect.width, rect.height);
    context.setAttr("fillStyle", PLACEHOLDER_FILL);
    context.fill();

    context.beginPath();
    context.rect(
        rect.x + borderWidth / 2,
        rect.y + borderWidth / 2,
        rect.width - borderWidth,
        rect.height - borderWidth,
    );
    context.setAttr("strokeStyle", PLACEHOLDER_BORDER);
    context.setAttr("lineWidth", borderWidth);
    context.stroke();

    if (icon) {
        const iconSize = Math.min(rect.width, rect.height) * PLACEHOLDER_ICON_FILL;
        context.drawImage(
            icon,
            rect.x + rect.width / 2 - iconSize / 2,
            rect.y + rect.height / 2 - iconSize / 2,
            iconSize,
            iconSize,
        );
    }

    context.restore();
}

type DrawBoxContents = (context: KonvaContext, shape: KonvaShapeNode, box: Size) => void;

type BoxElementProps = {
    element: CanvasElement;
    x: number;
    y: number;
    size: Size;
    draw: DrawBoxContents;
    onSelect: () => void;
    onDragEnd: (node: KonvaNode) => void;
    onTransformEnd: (node: KonvaNode, afterReset?: (size: Size) => void) => void;
    registerNode: (element: CanvasElement, node: KonvaNode | null) => void;
};

function CanvasBoxElement({element, x, y, size, draw, onSelect, onDragEnd, onTransformEnd, registerNode}: BoxElementProps) {
    const boundsRef = useRef<KonvaRectNode>(null);
    const contentsRef = useRef<KonvaShapeNode>(null);

    const drawContents = useCallback((context: KonvaContext, shape: KonvaShapeNode) => {
        const group = shape.getParent();
        if (!group) return;

        // The Transformer scales the group while resizing, possibly non-uniformly.
        const scaleX = Math.max(0.0001, Math.abs(group.scaleX()));
        const scaleY = Math.max(0.0001, Math.abs(group.scaleY()));
        const box = {width: group.width() * scaleX, height: group.height() * scaleY};
        if (box.width <= 0 || box.height <= 0) return;

        context.save();
        // Undo the group's scale so contents are drawn in canvas pixels, undistorted.
        context.scale(1 / scaleX, 1 / scaleY);
        draw(context, shape, box);
        context.restore();
    }, [draw]);

    return (
        <Group
            ref={(node) => registerNode(element, node)}
            x={x + size.width / 2}
            y={y + size.height / 2}
            width={size.width}
            height={size.height}
            offsetX={size.width / 2}
            offsetY={size.height / 2}
            rotation={-element.rotation}
            draggable
            onClick={onSelect}
            onTap={onSelect}
            onDragStart={onSelect}
            onDragEnd={(event) => onDragEnd(event.target)}
            onTransformEnd={(event) => onTransformEnd(event.target, (size) => {
                boundsRef.current?.size(size);
                contentsRef.current?.size(size);
            })}
        >
            {/* The element's logical bounds: the selection/resize target, even
                where the contents leave margins. */}
            <Rect
                ref={boundsRef}
                x={0}
                y={0}
                width={size.width}
                height={size.height}
                fill="rgba(0, 0, 0, 0.001)"
            />
            <Shape
                ref={contentsRef}
                x={0}
                y={0}
                width={size.width}
                height={size.height}
                sceneFunc={drawContents}
                listening={false}
            />
        </Group>
    );
}

type VideoPreview = {
    size: Size;
    frame: HTMLCanvasElement | null;
};

const videoPreviewCache = new Map<string, VideoPreview>();

function useVideoPreview(filepath: string): VideoPreview | null {
    const [loaded, setLoaded] = useState<{ filepath: string; preview: VideoPreview } | null>(null);

    useEffect(() => {
        if (!filepath || videoPreviewCache.get(filepath)?.frame) return;

        let active = true;
        const video = document.createElement("video");
        const release = () => {
            video.onloadedmetadata = null;
            video.onseeked = null;
            video.onerror = null;
            // Stop any further downloading of the video.
            video.removeAttribute("src");
            video.load();
        };
        const publish = (preview: VideoPreview) => {
            videoPreviewCache.set(filepath, preview);
            if (active) setLoaded({filepath, preview});
        };

        video.onloadedmetadata = () => {
            const size = {width: video.videoWidth, height: video.videoHeight};
            if (size.width <= 0 || size.height <= 0) {
                release();
                return;
            }
            // The size alone is enough to lay the element out while the frame loads.
            publish({size, frame: null});

            video.onseeked = () => {
                const frame = document.createElement("canvas");
                frame.width = size.width;
                frame.height = size.height;
                frame.getContext("2d")?.drawImage(video, 0, 0, size.width, size.height);
                release();
                publish({size, frame});
            };
            video.currentTime = Math.min(VIDEO_PREVIEW_TIME_S, video.duration || 0);
        };
        video.onerror = release;
        video.preload = "auto";
        video.muted = true;
        video.src = getImageURL(filepath);

        return () => {
            active = false;
            release();
        };
    }, [filepath]);

    return videoPreviewCache.get(filepath) ?? (loaded?.filepath === filepath ? loaded.preview : null);
}

type ElementProps<T extends CanvasElement> = Omit<BoxElementProps, "element" | "size" | "draw"> & {
    element: T;
};

function CanvasVideoElement({element, ...props}: ElementProps<VideoCanvasElement>) {
    const preview = useVideoPreview(element.filepath);
    const icon = useElementIconImage(element.type);
    const videoSize = preview?.size ?? null;
    const frame = preview?.frame ?? null;
    const {preserveAspectRatio} = element;
    const hasSize = element.size.width > 0 && element.size.height > 0;
    const size = hasSize ? element.size : videoSize ?? element.size;

    const drawVideo = useCallback<DrawBoxContents>((context, shape, box) => {
        const drawn = videoSize && preserveAspectRatio
            ? getContainedImageSize(videoSize.width, videoSize.height, box)
            : box;
        if (drawn.width <= 0 || drawn.height <= 0) return;

        const rect = {
            x: (box.width - drawn.width) / 2,
            y: (box.height - drawn.height) / 2,
            ...drawn,
        };
        if (frame) context.drawImage(frame, rect.x, rect.y, rect.width, rect.height);
        else drawIconPlaceholder(context, shape, rect, icon);
    }, [videoSize, frame, icon, preserveAspectRatio]);

    return <CanvasBoxElement element={element} size={size} draw={drawVideo} {...props}/>;
}

function CanvasRTMPElement({element, ...props}: ElementProps<RTMPCanvasElement>) {
    const icon = useElementIconImage(element.type);
    const drawRTMPStream = useCallback<DrawBoxContents>((context, shape, box) =>
        drawIconPlaceholder(context, shape, {x: 0, y: 0, ...box}, icon), [icon]);

    return <CanvasBoxElement element={element} size={element.size} draw={drawRTMPStream} {...props}/>;
}

type TextElementProps = {
    element: TextCanvasElement;
    // Top-left corner of the unrotated text
    x: number;
    y: number;
    onSelect: () => void;
    onDragEnd: (node: KonvaNode) => void;
    onRotateEnd: (node: KonvaNode) => void;
    registerNode: (element: CanvasElement, node: KonvaNode | null) => void;
    fontLoaded: boolean;
};

function CanvasTextElement({element, x, y, onSelect, onDragEnd, onRotateEnd, registerNode, fontLoaded}: TextElementProps) {
    const textRef = useRef<KonvaTextNode>(null);
    // Text elements have no size property, so measure the rendered text to find
    // its center, which is used as the rotation origin.
    const [textSize, setTextSize] = useState<Size>({width: 0, height: 0});

    useLayoutEffect(() => {
        const measure = () => {
            const node = textRef.current;
            if (!node) return;
            // Konva caches text metrics, so recompute them in case a font finished loading.
            node._setTextData();
            const width = node.width();
            const height = node.height();
            setTextSize((prev) =>
                prev.width === width && prev.height === height ? prev : {width, height});
        };

        measure();
        document.fonts.addEventListener("loadingdone", measure);
        return () => document.fonts.removeEventListener("loadingdone", measure);
    }, [element.text, element.fontPath, element.fontSize, fontLoaded]);

    const hexColor =
        "#" + [element.color.r, element.color.g, element.color.b]
            .map((value: number) => value.toString(16).padStart(2, "0"))
            .join("");

    return (
        <Text
            ref={(node) => {
                textRef.current = node;
                registerNode(element, node);
            }}
            x={x + textSize.width / 2}
            y={y + textSize.height / 2}
            offsetX={textSize.width / 2}
            offsetY={textSize.height / 2}
            rotation={-element.rotation}
            text={element.text}
            fontSize={element.fontSize}
            fill={hexColor}
            align="left"
            verticalAlign="top"
            // Fall back until the font file arrives; switching the
            // family afterwards makes Konva re-measure and redraw.
            fontFamily={fontLoaded ? `"${element.fontPath}"` : "sans-serif"}
            wrap="none"
            padding={0}
            draggable
            onClick={onSelect}
            onTap={onSelect}
            onDragStart={onSelect}
            onDragEnd={(event) => onDragEnd(event.target)}
            onTransformEnd={(event) => onRotateEnd(event.target)}
        />
    );
}

export default function Canvas() {
    const {
        status,
        matrices,
        canvasSize,
        canvas,
        canvasLoading,
        canvasError,
        selectedCanvasElementId,
        selectCanvasElement,
        moveCanvasElement,
        transformCanvasElement,
        loadedFonts,
        ensureFontLoaded,
    } = useVideoWall();

    const containerRef = useRef<HTMLDivElement>(null);
    const [width, setWidth] = useState(0);
    const [height, setHeight] = useState(0);
    const stageRef = useRef<KonvaStage>(null);
    const transformerRef = useRef<KonvaTransformer>(null);
    const panRef = useRef<PanState | null>(null);
    const elementNodesRef = useRef<Map<string, KonvaNode>>(new Map());
    const fittedMatricesRef = useRef<typeof matrices | null>(null);

    const layers = [...canvas].reverse();

    // Load only the fonts that text elements on the canvas actually use.
    useEffect(() => {
        const usedFonts = new Set(
            canvas.flatMap((element) => element.type === "text" && element.fontPath ? [element.fontPath] : []),
        );
        for (const fontName of usedFonts) {
            void ensureFontLoaded(fontName).catch(() => undefined);
        }
    }, [canvas, ensureFontLoaded]);

    const registerNode = useCallback((element: CanvasElement, node: KonvaNode | null) => {
        if (node) elementNodesRef.current.set(element.id, node);
        else elementNodesRef.current.delete(element.id);

        if (selectedCanvasElementId === element.id && transformerRef.current) {
            transformerRef.current.nodes(node ? [node] : []);
            transformerRef.current.getLayer()?.batchDraw();
            transformerRef.current.resizeEnabled(element.type != "text");
        }
    }, [selectedCanvasElementId]);

    useEffect(() => {
        const element = containerRef.current;
        if (!element) return;

        const observer = new ResizeObserver(([entry]) => {
            setWidth(entry.contentRect.width);
            setHeight(entry.contentRect.height);
        });

        observer.observe(element);
        return () => observer.disconnect();
    }, []);

    useEffect(() => {
        function handleMouseMove(e: MouseEvent) {
            const pan = panRef.current;
            const stage = stageRef.current;
            if (!pan || !stage) return;

            stage.position({
                x: pan.stageX + e.clientX - pan.startX,
                y: pan.stageY + e.clientY - pan.startY,
            });
        }

        function handleMouseUp() {
            panRef.current = null;
        }

        window.addEventListener("mousemove", handleMouseMove);
        window.addEventListener("mouseup", handleMouseUp);
        return () => {
            window.removeEventListener("mousemove", handleMouseMove);
            window.removeEventListener("mouseup", handleMouseUp);
        };
    }, []);

    useEffect(() => {
        const transformer = transformerRef.current;
        if (!transformer) return;

        const selectedNode = selectedCanvasElementId
            ? elementNodesRef.current.get(selectedCanvasElementId)
            : undefined;
        transformer.nodes(selectedNode ? [selectedNode] : []);
        transformer.getLayer()?.batchDraw();
    }, [selectedCanvasElementId, layers, canvasLoading, width, height]);

    // Zoom to fit the canvas
    useEffect(() => {
        const stage = stageRef.current;
        if (!stage) {
            fittedMatricesRef.current = null;
            return;
        }
        if (matrices.length === 0 || fittedMatricesRef.current === matrices) return;
        if (width <= 0 || height <= 0 || canvasSize.width <= 0 || canvasSize.height <= 0) return;

        const scale = ZOOM_TO_FIT_FILL * Math.min(width / canvasSize.width, height / canvasSize.height);
        stage.scale({x: scale, y: scale});
        stage.position({x: (width / 2) * (1 - scale), y: (height / 2) * (1 - scale)});
        stage.batchDraw();
        fittedMatricesRef.current = matrices;
    }, [matrices, canvasSize, width, height, status, canvasLoading]);

    function handleMouseDown(e: KonvaEventObject<MouseEvent>) {
        const evt = e.evt;
        const isMiddleButton = evt.button === 1;
        const isShiftLeftButton = evt.button === 0 && evt.shiftKey;
        if (!isMiddleButton && !isShiftLeftButton) return;

        evt.preventDefault();
        const stage = stageRef.current;
        if (!stage) return;

        panRef.current = {
            startX: evt.clientX,
            startY: evt.clientY,
            stageX: stage.x(),
            stageY: stage.y(),
        };
    }

    function handleWheel(e: KonvaEventObject<WheelEvent>) {
        e.evt.preventDefault();
        const stage = stageRef.current;
        if (!stage) return;

        const oldScale = stage.scaleX();
        const pointer = stage.getPointerPosition();
        if (!pointer) return;

        const mousePointTo = {
            x: (pointer.x - stage.x()) / oldScale,
            y: (pointer.y - stage.y()) / oldScale,
        };

        let direction = e.evt.deltaY > 0 ? 1 : -1;
        if (e.evt.ctrlKey) direction = -direction;
        const scaleBy = 1.02;
        let newScale = direction > 0 ? oldScale * scaleBy : oldScale / scaleBy;
        let newPos = {
            x: pointer.x - mousePointTo.x * newScale,
            y: pointer.y - mousePointTo.y * newScale,
        };

        if (Math.abs(e.evt.deltaX) > 0) {
            newPos = {
                x: stage.position().x - e.evt.deltaX / 2,
                y: stage.position().y - e.evt.deltaY / 2,
            };
            newScale = oldScale;
        }

        stage.position(newPos);
        stage.scale({x: newScale, y: newScale});
    }

    function getCanvasPos(location: Location): Location {
        return {
            x: width / 2 + location.x - canvasSize.width / 2,
            y: height / 2 + location.y - canvasSize.height / 2,
        };
    }

    function fromCanvasPos(x: number, y: number): Location {
        return {
            x: x - width / 2 + canvasSize.width / 2,
            y: y - height / 2 + canvasSize.height / 2,
        };
    }

    function handleElementDragEnd(element: CanvasElement, node: KonvaNode) {
        // Nodes are positioned by their center (the rotation origin), with the
        // offset being the distance from the top-left corner to the center.
        const location = fromCanvasPos(
            node.x() - node.offsetX(),
            node.y() - node.offsetY(),
        );
        void moveCanvasElement(element.id, location);
    }

    function handleElementTransformEnd(
        element: CanvasElement,
        node: KonvaNode,
        afterReset?: (size: Size) => void,
    ) {
        const nextSize: Size = {
            width: Math.max(1, Math.round(node.width() * Math.abs(node.scaleX()))),
            height: Math.max(1, Math.round(node.height() * Math.abs(node.scaleY()))),
        };
        const nextRotationCCW = -node.rotation();

        node.width(nextSize.width);
        node.height(nextSize.height);
        node.scaleX(1);
        node.scaleY(1);
        node.offsetX(nextSize.width / 2);
        node.offsetY(nextSize.height / 2);
        afterReset?.(nextSize);
        node.getLayer()?.batchDraw();

        const location = fromCanvasPos(
            node.x() - nextSize.width / 2,
            node.y() - nextSize.height / 2,
        );

        void transformCanvasElement(element.id, location, nextSize, nextRotationCCW);
    }

    function handleTextRotateEnd(element: CanvasElement, node: KonvaNode) {
        // Resizing is disabled for text, so only the rotation can change.
        void transformCanvasElement(element.id, element.location, element.size, -node.rotation());
    }

    //const selectedElement = layers.find((element) => element.id === selectedCanvasElementId);

    return (
        <div ref={containerRef} className="panel-content canvas-content" aria-busy={canvasLoading}>
            {status !== "connected" ? (
                <p className="empty-state">No video wall connected.</p>
            ) : canvasLoading ? (
                <p className="empty-state">Loading canvas…</p>
            ) : (
                <>
                    {canvasError && <p className="panel-error" role="alert">{canvasError}</p>}
                    <Stage
                        width={width}
                        height={height}
                        ref={stageRef}
                        onWheel={handleWheel}
                        onMouseDown={handleMouseDown}
                        onClick={(event) => {
                            if (event.target === event.target.getStage()) selectCanvasElement(null);
                        }}
                        onTap={(event) => {
                            if (event.target === event.target.getStage()) selectCanvasElement(null);
                        }}
                    >
                        <Layer listening={false}>
                            {matrices.map((matrix, index) => {
                                const pos = getCanvasPos(matrix.location);
                                return (
                                    <Rect
                                        x={pos.x}
                                        y={pos.y}
                                        width={matrix.size.width}
                                        height={matrix.size.height}
                                        fill="#2C2C2C"
                                        key={index}
                                    />
                                );
                            })}
                        </Layer>

                        <Layer>
                            {layers.map((element) => {
                                const topLeft = getCanvasPos(element.location);
                                const centerX = topLeft.x + element.size.width / 2;
                                const centerY = topLeft.y + element.size.height / 2;
                                const onSelect = () => selectCanvasElement(element.id);
                                const onDragEnd = (node: KonvaNode) => handleElementDragEnd(element, node);

                                if (element.type === "image") {
                                    return (
                                        <CanvasImageElement
                                            key={element.id}
                                            element={element}
                                            x={centerX}
                                            y={centerY}
                                            onSelect={onSelect}
                                            onDragEnd={onDragEnd}
                                            onTransformEnd={(node, afterReset) => handleElementTransformEnd(element, node, afterReset)}
                                            registerNode={registerNode}
                                        />
                                    );
                                }

                                if (element.type === "video") {
                                    return (
                                        <CanvasVideoElement
                                            key={element.id}
                                            element={element}
                                            x={topLeft.x}
                                            y={topLeft.y}
                                            onSelect={onSelect}
                                            onDragEnd={onDragEnd}
                                            onTransformEnd={(node, afterReset) => handleElementTransformEnd(element, node, afterReset)}
                                            registerNode={registerNode}
                                        />
                                    );
                                }

                                if (element.type === "rtmp") {
                                    return (
                                        <CanvasRTMPElement
                                            key={element.id}
                                            element={element}
                                            x={topLeft.x}
                                            y={topLeft.y}
                                            onSelect={onSelect}
                                            onDragEnd={onDragEnd}
                                            onTransformEnd={(node, afterReset) => handleElementTransformEnd(element, node, afterReset)}
                                            registerNode={registerNode}
                                        />
                                    );
                                }

                                if (element.type === "text") {
                                    return (
                                        <CanvasTextElement
                                            key={element.id}
                                            element={element}
                                            x={topLeft.x}
                                            y={topLeft.y}
                                            onSelect={onSelect}
                                            onDragEnd={onDragEnd}
                                            onRotateEnd={(node) => handleTextRotateEnd(element, node)}
                                            registerNode={registerNode}
                                            fontLoaded={loadedFonts.has(element.fontPath)}
                                        />
                                    );
                                }

                                return (
                                    <Rect
                                        key={element.id}
                                        ref={(node) => registerNode(element, node)}
                                        x={centerX}
                                        y={centerY}
                                        width={element.size.width}
                                        height={element.size.height}
                                        offsetX={element.size.width / 2}
                                        offsetY={element.size.height / 2}
                                        rotation={-element.rotation}
                                        fill="#ff0000"
                                        draggable
                                        onClick={onSelect}
                                        onTap={onSelect}
                                        onDragStart={onSelect}
                                        onDragEnd={(event) => onDragEnd(event.target)}
                                        onTransformEnd={(event) => handleElementTransformEnd(element, event.target)}
                                    />
                                );
                            })}
                        </Layer>

                        <Layer>
                            <Transformer
                                ref={transformerRef}
                                rotateEnabled
                                keepRatio={false}
                                flipEnabled={false}
                                rotateAnchorOffset={28}
                                boundBoxFunc={(oldBox, newBox) => {
                                    if (newBox.width < 5 || newBox.height < 5) return oldBox;
                                    return newBox;
                                }}
                            />
                        </Layer>
                    </Stage>
                </>
            )}
        </div>
    );
}
