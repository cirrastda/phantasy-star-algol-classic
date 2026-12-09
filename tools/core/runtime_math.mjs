/**
 * Reference implementation of Phantasy Star Algol Classic core runtime math
 * (mirrors src/core/multipliers.cpp and src/hud/layout_calculator.cpp 1:1).
 */

export const ALLOWED_MULTIPLIERS = [0.5, 1.0, 2.0, 4.0];

export function isAllowedMultiplier(mult) {
  return ALLOWED_MULTIPLIERS.includes(mult);
}

export function applyRewardMultiplier(baseValue, multiplier, maxCap = 9999999) {
  if (!Number.isFinite(baseValue) || baseValue <= 0) {
    return 0;
  }
  if (!isAllowedMultiplier(multiplier)) {
    throw new RangeError(`Unsupported multiplier: ${multiplier}. Allowed: ${ALLOWED_MULTIPLIERS.join(', ')}`);
  }
  const scaled = Math.round(baseValue * multiplier);
  return Math.min(Math.max(1, scaled), maxCap);
}

export function computeScreenLayout({
  windowWidth,
  windowHeight,
  aspectRatio,
  showMaps,
  fullscreenMapOpacity = 0.65,
}) {
  if (aspectRatio === '4:3') {
    const idealGameWidth = Math.min(windowWidth, Math.floor((windowHeight * 4) / 3));
    const sidebarWidth = Math.max(0, windowWidth - idealGameWidth);
    const sidebarVisible = sidebarWidth > 0;
    const halfHeight = Math.floor(windowHeight / 2);

    return {
      gameViewport: { x: 0, y: 0, width: idealGameWidth, height: windowHeight },
      sidebarRect: { x: idealGameWidth, y: 0, width: sidebarWidth, height: windowHeight },
      partyStatusRect: sidebarVisible
        ? { x: idealGameWidth, y: 0, width: sidebarWidth, height: showMaps ? halfHeight : windowHeight }
        : { x: 0, y: 0, width: 0, height: 0 },
      automapRect:
        sidebarVisible && showMaps
          ? { x: idealGameWidth, y: halfHeight, width: sidebarWidth, height: windowHeight - halfHeight }
          : { x: 0, y: 0, width: 0, height: 0 },
      sidebarVisible,
      automapVisible: sidebarVisible && showMaps,
      automapTranslucent: false,
      automapOpacity: 1.0,
    };
  }

  if (aspectRatio === '16:9') {
    const margin = 24;
    const mapW = Math.max(180, Math.floor(windowWidth / 5));
    const mapH = Math.max(180, Math.floor(windowHeight / 3));
    return {
      gameViewport: { x: 0, y: 0, width: windowWidth, height: windowHeight },
      sidebarRect: { x: 0, y: 0, width: 0, height: 0 },
      partyStatusRect: { x: 0, y: 0, width: 0, height: 0 },
      automapRect: showMaps
        ? { x: windowWidth - mapW - margin, y: margin, width: mapW, height: mapH }
        : { x: 0, y: 0, width: 0, height: 0 },
      sidebarVisible: false,
      automapVisible: showMaps,
      automapTranslucent: showMaps,
      automapOpacity: showMaps ? Math.min(1.0, Math.max(0.1, fullscreenMapOpacity)) : 0.0,
    };
  }

  throw new RangeError(`Unsupported aspectRatio: ${aspectRatio}`);
}
