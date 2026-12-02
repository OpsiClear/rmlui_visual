/**
 * QR Code component for SolidJS using qrcode-generator library
 */

import { type Component, createEffect } from "solid-js";
import qrcode from "qrcode-generator";

interface QRCodeProps {
  value: string;
  size?: number;
  fgColor?: string;
  bgColor?: string;
  level?: "L" | "M" | "Q" | "H";
  style?: Record<string, string>;
}

export const QRCode: Component<QRCodeProps> = (props) => {
  let canvasRef: HTMLCanvasElement | undefined;

  createEffect(() => {
    if (!canvasRef) return;

    const value = props.value;
    const size = props.size || 256;
    const fgColor = props.fgColor || "#000000";
    const bgColor = props.bgColor || "#ffffff";
    const level = props.level || "M";

    const ctx = canvasRef.getContext("2d");
    if (!ctx) return;

    // Set canvas dimensions
    canvasRef.width = size;
    canvasRef.height = size;

    // Generate QR code using qrcode-generator
    // Type 0 = auto-detect version based on data length
    const qr = qrcode(0, level);
    qr.addData(value);
    qr.make();

    const moduleCount = qr.getModuleCount();
    const moduleSize = size / moduleCount;

    // Draw background
    ctx.fillStyle = bgColor;
    ctx.fillRect(0, 0, size, size);

    // Draw QR code modules
    ctx.fillStyle = fgColor;
    for (let row = 0; row < moduleCount; row++) {
      for (let col = 0; col < moduleCount; col++) {
        if (qr.isDark(row, col)) {
          ctx.fillRect(
            col * moduleSize,
            row * moduleSize,
            moduleSize,
            moduleSize,
          );
        }
      }
    }
  });

  return (
    <canvas
      ref={canvasRef}
      style={{
        width: "100%",
        height: "auto",
        ...props.style,
      }}
    />
  );
};

export default QRCode;
