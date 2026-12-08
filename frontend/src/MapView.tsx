/**
 * @file MapView.tsx
 * @brief The map: dive sites and clusters, the hover preview, the site card, the Discover panel, and add-site
 * mode.
 */

import {
  AttributionControl,
  type ExpressionSpecification,
  type GeoJSONSource,
  GeolocateControl,
  Map,
  Marker,
  NavigationControl,
  Popup,
  setWorkerUrl,
} from "maplibre-gl";
import workerUrl from "maplibre-gl/dist/maplibre-gl-worker.mjs?url";
import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
} from "react";

import { AddSiteForm } from "./AddSiteForm";
import {
  type ClusterProperties,
  fetchSiteClusters,
  fetchSitePosts,
  type Post,
  type SiteFeature,
  type SiteProperties,
  toBBox,
} from "./api";
import { useAuth } from "./auth";
import { DiscoverPanel } from "./DiscoverPanel";
import { type CardAnchor, SiteCard } from "./SiteCard";
import { renderSitePreview } from "./sitePreview";

// By default MapLibre looks for its worker script at a path relative to its own file. After Vite's bundling
// that path no longer holds, so Vite is told to emit the worker as a static asset and MapLibre is given its
// URL explicitly.
setWorkerUrl(workerUrl);

/**
 * @brief Style URL of OpenFreeMap's free vector basemap; no API key is needed.
 */
const STYLE_URL = "https://tiles.openfreemap.org/styles/dark";

/**
 * @brief Centre `[lng, lat]` of the initial view: near Auckland.
 */
const INITIAL_CENTER: [number, number] = [174.76, -36.85];
/**
 * @brief Zoom level of the initial view.
 */
const INITIAL_ZOOM = 8;

/**
 * @brief Id of the GeoJSON source that holds both single sites and clusters.
 */
const SITES_SOURCE = "sites";
/**
 * @brief Id of the circle layer for single sites.
 */
const SITES_LAYER = "sites-circle";
/**
 * @brief Id of the circle layer for clusters.
 */
const CLUSTERS_LAYER = "clusters-circle";

/**
 * @brief Fraction by which the queried area exceeds the viewport on each side.
 *
 * With it, circles whose centre is off screen but which partly show on screen are still drawn. The clustering
 * itself is done by the backend on a fixed grid and its result does not depend on the viewport, so loading
 * extra area is not needed to get the numbers right.
 */
const QUERY_PADDING = 0.1;

/**
 * @brief Highest zoom level reached when a cluster is clicked. The backend no longer clusters at level 12 and
 * above.
 */
const CLUSTER_CLICK_MAX_ZOOM = 12;

/**
 * @brief Time in milliseconds the mouse must stay on a site before its preview is loaded, so that passing
 * over a row of sites does not send a request for each.
 */
const HOVER_DELAY_MS = 150;

/**
 * @brief Minimum zoom level when jumping to a site from Discover; it guarantees the site is no longer merged
 * into a cluster.
 */
const DISCOVER_ZOOM = 13;

/**
 * @brief Radius of a cluster circle in pixels, determined by the number of sites in it.
 *
 * With few sites every additional site makes the circle visibly larger; with many, growth slows down so that
 * a big cluster does not cover half the screen.
 */
const CLUSTER_RADIUS: ExpressionSpecification = [
  "interpolate",
  ["linear"],
  ["get", "point_count"],
  2, 11,
  3, 15,
  5, 20,
  10, 27,
  20, 34,
  50, 42,
  200, 52,
];

/**
 * @brief Colours of a cluster's outer ring, graded by the total number of posts in the cluster.
 *
 * @remarks The layer's step expression applies `few` from 1 post, `some` from 5, `many` from 20, and `none`
 * below 1.
 */
const RING_COLORS = {
  none: "#8a8a8a",
  few: "#d9c400",
  some: "#9ccc1e",
  many: "#22c03c",
};

/**
 * @brief A map position in degrees.
 */
type LngLat = { lng: number; lat: number };

/**
 * @brief Fill colour of a site the user has not visited.
 */
const COLOR_DEFAULT = "#f5c518";
/**
 * @brief Fill colour of a site the user has visited.
 */
const COLOR_VISITED = "#2ecc71";

/**
 * @brief The map of dive sites together with the UI that floats over it.
 *
 * Creates the MapLibre map once on mount and, after every map move, asks the backend for the sites and
 * clusters of the current viewport. On top of the map it renders the load-error and hint banners, the "mine
 * only" and Discover buttons, the add-site button, the SiteCard of the selected site, the DiscoverPanel, and
 * the AddSiteForm for a picked position.
 *
 * @returns The map area element.
 * @remarks Takes no props; the login state comes from useAuth. Adding a site requires a login: when logged
 * out, the add button opens the login dialog instead.
 * @see SiteCard
 * @see DiscoverPanel
 * @see AddSiteForm
 */
export function MapView() {
  const wrapRef = useRef<HTMLDivElement>(null);
  const containerRef = useRef<HTMLDivElement>(null);
  const mapRef = useRef<Map | null>(null);
  const refreshRef = useRef<() => void>(() => {
    // Replaced by the real refresh function once the map has been created.
  });

  const { user, promptLogin } = useAuth();
  const userId = user?.id ?? null;

  const [adding, setAdding] = useState(false);
  const [selected, setSelected] = useState<SiteProperties | null>(null);
  // Where the mouse clicked when the card was opened; the card appears there. Null when the card was not
  // opened by clicking the map (for example when jumping over from Discover).
  const [cardAnchor, setCardAnchor] = useState<CardAnchor | null>(null);
  const [draft, setDraft] = useState<LngLat | null>(null);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [discovering, setDiscovering] = useState(false);
  // "Mine only": show only the sites the user has visited. After logging out the switch stops applying by
  // itself.
  const [mineOnlyWanted, setMineOnly] = useState(false);
  const mineOnly = mineOnlyWanted && user !== null;

  // The map's event handlers are registered only once; they read the latest state through refs.
  const addingRef = useRef(adding);
  const selectedIdRef = useRef<number | null>(null);
  const mineOnlyRef = useRef(mineOnly);
  // Refs must not be written while rendering. A layout effect runs after every render and before any other
  // effect of this component, so the effects below (and the map's handlers) always see the latest values.
  useLayoutEffect(() => {
    addingRef.current = adding;
    selectedIdRef.current = selected?.id ?? null;
    mineOnlyRef.current = mineOnly;
  });

  useEffect(() => {
    const map = new Map({
      container: containerRef.current!,
      style: STYLE_URL,
      center: INITIAL_CENTER,
      zoom: INITIAL_ZOOM,
      // The default attribution control starts out expanded; below it is replaced with one added by hand that
      // starts collapsed.
      attributionControl: false,
    });
    mapRef.current = map;

    // The attribution is collapsed into an ⓘ button at the bottom right and expands only on click. The
    // licence of the map data requires the attribution to be kept, so it cannot simply be removed.
    map.addControl(new AttributionControl({ compact: true }), "bottom-right");
    // Even in compact mode it still expands itself once: at the moment the basemap style has loaded and the
    // attribution text is filled in. Wait for that moment and collapse it; from then on it only follows the
    // user's clicks.
    const attribution = map
      .getContainer()
      .querySelector(".maplibregl-ctrl-attrib");
    const collapseOnce = new MutationObserver(() => {
      if (attribution?.classList.contains("maplibregl-compact-show")) {
        collapseOnce.disconnect();
        attribution.classList.remove("maplibregl-compact-show");
        attribution.removeAttribute("open");
      }
    });
    if (attribution) {
      collapseOnce.observe(attribution, {
        attributes: true,
        attributeFilter: ["class"],
      });
    }

    map.addControl(new NavigationControl(), "bottom-right");
    map.addControl(
      new GeolocateControl({ trackUserLocation: true }),
      "bottom-right",
    );

    // Errors inside the map (style, source, layer configuration and so on) are silent by default; log them to
    // the console to make troubleshooting easier.
    map.on("error", (event) => console.error("地图错误", event.error));

    let inFlight: AbortController | null = null;

    // ---- Hover preview: when the mouse rests on a site, pop up its posts ----
    // The popup is only for looking at and receives no mouse events (the stylesheet sets pointer-events:
    // none); otherwise the mouse touching the popup would count as leaving the site and the popup would
    // flicker.
    const previewPopup = new Popup({
      closeButton: false,
      closeOnClick: false,
      offset: 14,
      maxWidth: "300px",
      className: "preview-popup",
    });
    // Reuse the result when the same site is hovered repeatedly within a short time. Promises are stored, so
    // no second request is sent while the first has not returned yet.
    const previewCache = new globalThis.Map<number, Promise<Post[]>>();
    let hoveredId: number | null = null;
    let hoverTimer: number | undefined;

    const hidePreview = () => {
      window.clearTimeout(hoverTimer);
      hoveredId = null;
      previewPopup.remove();
    };

    const showPreview = (site: SiteProperties, position: [number, number]) => {
      let posts = previewCache.get(site.id);
      if (!posts) {
        posts = fetchSitePosts(site.id);
        previewCache.set(site.id, posts);
      }

      previewPopup
        .setLngLat(position)
        .setDOMContent(renderSitePreview(site, { status: "loading" }))
        .addTo(map);

      posts
        .then((loaded) => {
          // By the time the request returns, the mouse may already have moved elsewhere.
          if (hoveredId === site.id) {
            previewPopup.setDOMContent(
              renderSitePreview(site, { status: "loaded", posts: loaded }),
            );
          }
        })
        .catch(() => {
          previewCache.delete(site.id);
          if (hoveredId === site.id) {
            previewPopup.setDOMContent(
              renderSitePreview(site, { status: "error" }),
            );
          }
        });
    };

    // Ask the backend for the sites and clusters of the current viewport and zoom level; when the viewport
    // changes quickly, cancel the older request that has not returned yet.
    const refresh = () => {
      // The data may have changed (a new post, the login state and so on), so the preview cache is
      // invalidated as well.
      previewCache.clear();
      inFlight?.abort();
      const controller = new AbortController();
      inFlight = controller;

      const bounds = map.getBounds();
      const bbox = toBBox(
        bounds.getWest(),
        bounds.getSouth(),
        bounds.getEast(),
        bounds.getNorth(),
        QUERY_PADDING,
      );

      fetchSiteClusters(bbox, map.getZoom(), {
        mineOnly: mineOnlyRef.current,
        signal: controller.signal,
      })
        .then((sites) => {
          // setData returns a promise that settles once the map has taken the data over; nothing here
          // depends on that moment, so it is deliberately not awaited.
          void map.getSource<GeoJSONSource>(SITES_SOURCE)?.setData(sites);
          setLoadError(null);
        })
        .catch((cause: unknown) => {
          if (!controller.signal.aborted) {
            setLoadError(
              cause instanceof Error ? cause.message : "加载潜点失败",
            );
          }
        });
    };
    refreshRef.current = refresh;

    map.on("load", () => {
      map.addSource(SITES_SOURCE, {
        type: "geojson",
        data: { type: "FeatureCollection", features: [] },
      });
      // The data mixes two kinds of features: clusters produced by the backend carry point_count, single
      // sites do not. The layers below filter on this property.

      // ---- Clusters: light fill + an outer ring coloured by the total number of posts ----
      map.addLayer({
        id: CLUSTERS_LAYER,
        type: "circle",
        source: SITES_SOURCE,
        filter: ["has", "point_count"],
        // Small circles are drawn on top of large ones, so they are not covered.
        layout: { "circle-sort-key": ["-", ["get", "point_count"]] },
        paint: {
          "circle-color": "#e8e8e8",
          "circle-radius": CLUSTER_RADIUS,
          // A circle is drawn at the centroid of its members, so neighbouring circles can end up very close:
          // being slightly transparent, both remain visible when they overlap.
          "circle-opacity": 0.92,
          "circle-stroke-width": ["interpolate", ["linear"], ["get", "point_count"], 2, 3, 50, 6],
          "circle-stroke-color": [
            "step",
            ["get", "post_count"],
            RING_COLORS.none,
            1,
            RING_COLORS.few,
            5,
            RING_COLORS.some,
            20,
            RING_COLORS.many,
          ],
        },
      });
      map.addLayer({
        id: "clusters-count",
        type: "symbol",
        source: SITES_SOURCE,
        filter: ["has", "point_count"],
        layout: {
          "text-field": ["to-string", ["get", "post_count"]],
          "text-font": ["Noto Sans Bold"],
          // The font size grows along with the circle.
          "text-size": ["interpolate", ["linear"], ["get", "point_count"], 2, 11, 10, 15, 50, 20, 200, 24],
          "text-allow-overlap": true,
        },
        paint: { "text-color": "#0d0d0d" },
      });

      // ---- Single sites ----
      map.addLayer({
        id: SITES_LAYER,
        type: "circle",
        source: SITES_SOURCE,
        filter: ["!", ["has", "point_count"]],
        paint: {
          "circle-radius": 9,
          // Visited sites are green.
          "circle-color": [
            "case",
            ["get", "visited"],
            COLOR_VISITED,
            COLOR_DEFAULT,
          ],
          "circle-stroke-width": 2,
          "circle-stroke-color": "#0d0d0d",
        },
      });
      // Sites that have posts show the number of posts inside the dot.
      map.addLayer({
        id: "sites-count",
        type: "symbol",
        source: SITES_SOURCE,
        filter: ["all", ["!", ["has", "point_count"]], [">", ["get", "post_count"], 0]],
        layout: {
          "text-field": ["to-string", ["get", "post_count"]],
          "text-font": ["Noto Sans Bold"],
          "text-size": 11,
          "text-allow-overlap": true,
        },
        paint: { "text-color": "#0d0d0d" },
      });
      map.addLayer({
        id: "sites-label",
        type: "symbol",
        source: SITES_SOURCE,
        filter: ["!", ["has", "point_count"]],
        layout: {
          "text-field": ["get", "name"],
          "text-font": ["Noto Sans Regular"],
          "text-size": 12,
          "text-anchor": "top",
          "text-offset": [0, 1.1],
          "text-optional": true,
        },
        paint: {
          "text-color": "#f2f2f2",
          "text-halo-color": "#0d0d0d",
          "text-halo-width": 1.5,
        },
      });

      refresh();
      map.on("moveend", refresh);
    });

    map.on("click", (event) => {
      if (addingRef.current) {
        setDraft({ lng: event.lngLat.wrap().lng, lat: event.lngLat.lat });
      }
    });

    map.on("click", SITES_LAYER, (event) => {
      const feature = event.features?.[0];
      if (addingRef.current || feature?.geometry.type !== "Point") {
        return;
      }
      hidePreview();
      setDiscovering(false);
      // Convert the mouse position into coordinates relative to the whole map area: the card is positioned
      // relative to that area, whereas the map itself moves aside to the right while the sidebar is open, so
      // the two origins do not necessarily coincide.
      const wrap = wrapRef.current?.getBoundingClientRect();
      setCardAnchor(
        wrap
          ? {
              x: event.originalEvent.clientX - wrap.left,
              y: event.originalEvent.clientY - wrap.top,
            }
          : null,
      );
      setSelected(feature.properties as SiteProperties);
    });

    // mousemove rather than mouseenter: when two sites touch, sliding the mouse from one onto the other does
    // not fire enter.
    map.on("mousemove", SITES_LAYER, (event) => {
      const feature = event.features?.[0];
      if (feature?.geometry.type !== "Point") {
        return;
      }
      const site = feature.properties as SiteProperties;
      // While a position for a new site is being picked, or when this site's card is already open, no preview
      // is shown.
      if (addingRef.current || site.id === selectedIdRef.current) {
        hidePreview();
        return;
      }
      if (site.id === hoveredId) {
        return;
      }
      window.clearTimeout(hoverTimer);
      hoveredId = site.id;
      const position = feature.geometry.coordinates as [number, number];
      hoverTimer = window.setTimeout(
        () => showPreview(site, position),
        HOVER_DELAY_MS,
      );
    });
    map.on("mouseleave", SITES_LAYER, hidePreview);
    // As soon as the map moves, the position the popup points at is no longer right.
    map.on("movestart", hidePreview);

    // Clicking a cluster: zoom the map to the extent that just fits all sites in the cluster.
    map.on("click", CLUSTERS_LAYER, (event) => {
      const feature = event.features?.[0];
      if (addingRef.current || !feature) {
        return;
      }
      const cluster = feature.properties as ClusterProperties;
      map.fitBounds(
        [
          [cluster.west, cluster.south],
          [cluster.east, cluster.north],
        ],
        { padding: 100, maxZoom: CLUSTER_CLICK_MAX_ZOOM },
      );
    });

    for (const layer of [SITES_LAYER, CLUSTERS_LAYER]) {
      map.on("mouseenter", layer, () => {
        if (!addingRef.current) {
          map.getCanvas().style.cursor = "pointer";
        }
      });
      map.on("mouseleave", layer, () => {
        if (!addingRef.current) {
          map.getCanvas().style.cursor = "";
        }
      });
    }

    return () => {
      collapseOnce.disconnect();
      hidePreview();
      inFlight?.abort();
      mapRef.current = null;
      map.remove();
    };
  }, []);

  // After a login or logout the visited state of every site has to follow the current user: close the open
  // card here and, on logout, switch "mine only" off; the effect below reloads the data.
  useEffect(() => {
    setSelected(null);
    if (userId === null) {
      setMineOnly(false);
    }
  }, [userId]);

  // After the user has changed or "mine only" has been toggled, the data on the map must be fetched again.
  useEffect(() => {
    refreshRef.current();
  }, [userId, mineOnly]);

  // In add mode, change the cursor to a crosshair.
  useEffect(() => {
    const canvas = mapRef.current?.getCanvas();
    if (canvas) {
      canvas.style.cursor = adding ? "crosshair" : "";
    }
  }, [adding]);

  // Put a temporary marker at the picked position.
  useEffect(() => {
    const map = mapRef.current;
    if (!map || !draft) {
      return;
    }
    const pin = document.createElement("div");
    pin.className = "draft-pin";
    pin.textContent = "📌";
    // The tip of the pin is at the bottom-left corner of this emoji; align the tip, not the centre of the
    // glyph, with the picked position.
    const marker = new Marker({ element: pin, anchor: "bottom-left" })
      .setLngLat(draft)
      .addTo(map);
    return () => {
      marker.remove();
    };
  }, [draft]);

  const stopAdding = useCallback(() => {
    setAdding(false);
    setDraft(null);
  }, []);

  const handleCreated = useCallback(() => {
    stopAdding();
    refreshRef.current();
  }, [stopAdding]);

  const startAdding = useCallback(() => {
    if (!user) {
      promptLogin();
      return;
    }
    setSelected(null);
    setDiscovering(false);
    setAdding(true);
  }, [user, promptLogin]);

  const toggleMineOnly = useCallback(() => {
    // After filtering, the site that is currently open may no longer be on the map, so close the card.
    setSelected(null);
    setMineOnly((value) => !value);
  }, []);

  const startDiscovering = useCallback(() => {
    setSelected(null);
    setDiscovering(true);
  }, []);

  // A site was picked in Discover: fly to it and open its card.
  const handleDiscovered = useCallback((site: SiteFeature) => {
    setDiscovering(false);
    // Discovered sites are all unvisited ones; with "mine only" on, nothing would be visible after flying
    // there.
    setMineOnly(false);
    setCardAnchor(null);
    setSelected(site.properties);

    const map = mapRef.current;
    if (map) {
      const [lng, lat] = site.geometry.coordinates;
      map.flyTo({
        center: [lng, lat],
        zoom: Math.max(map.getZoom(), DISCOVER_ZOOM),
        // The card will cover the lower half of the screen, so let the site end up above the centre.
        offset: [0, -map.getContainer().clientHeight / 4],
      });
    }
  }, []);

  const handleSiteChanged = useCallback((site: SiteProperties) => {
    setSelected(site);
    refreshRef.current();
  }, []);

  const handleSiteDeleted = useCallback(() => {
    setSelected(null);
    refreshRef.current();
  }, []);

  return (
    // While the sidebar is open a class name is added; the stylesheet uses it to move the map and the buttons
    // on the left to the right of the sidebar. When the size of the map container changes, MapLibre lays
    // itself out again, so resize does not need to be called by hand.
    <div
      ref={wrapRef}
      className={discovering && !adding ? "map-wrap with-sidebar" : "map-wrap"}
    >
      <div ref={containerRef} className="map" />

      {loadError && <div className="banner banner-error">{loadError}</div>}
      {adding && !draft && <div className="banner">点击地图选择潜点位置</div>}

      {!adding && (
        <div className="map-tools">
          {/* "Mine only" needs to know who "me" is, so it is not shown when logged out. */}
          {user && (
            <button
              className={mineOnly ? "small active" : "small"}
              onClick={toggleMineOnly}
              aria-pressed={mineOnly}
            >
              仅看我的
            </button>
          )}
          <button className="small" onClick={startDiscovering}>
            发现
          </button>
        </div>
      )}

      {!adding && (
        <button className="fab" onClick={startAdding}>
          ＋ 添加潜点
        </button>
      )}
      {adding && !draft && (
        <button className="fab" onClick={stopAdding}>
          取消
        </button>
      )}
      {selected && !adding && (
        <SiteCard
          key={selected.id}
          site={selected}
          anchor={cardAnchor}
          onChanged={handleSiteChanged}
          onDeleted={handleSiteDeleted}
          onClose={() => setSelected(null)}
        />
      )}
      {discovering && !adding && (
        <DiscoverPanel
          // After a login or logout the set of "unvisited" sites is different; a new key makes the panel
          // reload.
          key={user?.id ?? "anonymous"}
          loggedIn={user !== null}
          onPick={handleDiscovered}
          onClose={() => setDiscovering(false)}
        />
      )}
      {draft && (
        <AddSiteForm
          // Reset the form when the position changes.
          key={`${draft.lng},${draft.lat}`}
          location={draft}
          onCreated={handleCreated}
          onCancel={stopAdding}
        />
      )}
    </div>
  );
}
