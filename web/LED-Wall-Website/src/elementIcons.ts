import {Box, Globe, Image as ImageIcon, Images, type LucideIcon, Radio, Type, Video} from "lucide-react";

export function elementIcon(type: string): LucideIcon {
    switch (type) {
        case "image":
            return ImageIcon;
        case "video":
            return Video;
        case "carousel":
            return Images;
        case "rtmp":
            return Radio;
        case "text":
            return Type;
        case "web-browser":
            return Globe;
        default:
            return Box;
    }
}
