/**
 * @file main.tsx
 * @brief Application entry point: mounts the React tree into the #root element.
 *
 * Also imports the stylesheets. index.css is imported after MapLibre's stylesheet, so its rules come later in
 * the cascade and can override MapLibre's defaults.
 */

import { StrictMode } from "react";
import { createRoot } from "react-dom/client";

import { App } from "./App";
import "maplibre-gl/dist/maplibre-gl.css";
import "./index.css";

// index.html always contains #root, hence the non-null assertion. StrictMode enables React's extra
// development checks.
createRoot(document.getElementById("root")!).render(
  <StrictMode>
    <App />
  </StrictMode>,
);
