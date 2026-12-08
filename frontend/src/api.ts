/**
 * @file api.ts
 * @brief Backend API client: shared data types, the login token, the request wrapper, and one function per
 * endpoint.
 *
 * All backend paths are relative (/api/...); in development Vite proxies them to the backend (see
 * vite.config.ts).
 */

import type { Feature, FeatureCollection, Point } from "geojson";

/**
 * @brief Properties of a dive site, as carried in the `properties` of its GeoJSON feature.
 */
export type SiteProperties = {
  /** Site id. */
  id: number;
  /** Site name. */
  name: string;
  /** Country of the site, or null when not set. */
  country: string | null;
  /** Number of posts counted for the site; the frontend adjusts it only for public posts. */
  post_count: number;
  /** Whether the current user has marked the site as visited. */
  visited: boolean;
  /**
   * Whether the current user may delete it: they created it, and nobody else has visited it or written a post
   * about it.
   */
  deletable: boolean;
};

/**
 * @brief A dive site as a GeoJSON point feature.
 */
export type SiteFeature = Feature<Point, SiteProperties>;

/**
 * @brief Bounding box `[west, south, east, north]`; `west > east` means it crosses the 180° meridian.
 */
export type BBox = [west: number, south: number, east: number, north: number];

/**
 * @brief Request body for creating a dive site.
 */
export type NewSite = {
  /** Site name. */
  name: string;
  /** Longitude in degrees. */
  lon: number;
  /** Latitude in degrees. */
  lat: number;
  /** Country of the site; optional. */
  country?: string;
};

/**
 * @brief A photo attached to a post.
 */
export type Photo = {
  /** Time-limited download URL; it expires after about one hour. */
  url: string;
  /** Width in pixels, or null when unknown. */
  width: number | null;
  /** Height in pixels, or null when unknown. */
  height: number | null;
};

/**
 * @brief A post (dive log) written about a dive site.
 */
export type Post = {
  /** Post id. */
  id: number;
  /** Id of the site the post belongs to. */
  site_id: number;
  /** The author's user id and nickname. */
  author: { id: number; nickname: string };
  /** Title. */
  title: string;
  /** Body text; may be empty. */
  content: string;
  /** Date of the dive, or null when not given. */
  dive_date: string | null;
  /** Maximum depth in metres, or null when not given. */
  max_depth_m: number | null;
  /** "private" posts are visible only to their author. */
  visibility: "public" | "private";
  /** Creation time, as a timestamp string the Date constructor can parse. */
  created_at: string;
  /** Photos attached to the post. */
  photos: Photo[];
};

/**
 * @brief A photo that has been uploaded to object storage and is waiting to be attached to a post.
 */
export type UploadedPhoto = {
  /** Object-storage key returned by the presign endpoint. */
  key: string;
  /** Width in pixels. */
  width: number;
  /** Height in pixels. */
  height: number;
};

/**
 * @brief Request body for creating a post.
 */
export type NewPost = {
  /** Id of the site the post is about. */
  site_id: number;
  /** Title. */
  title: string;
  /** Body text; may be empty. */
  content: string;
  /** Date of the dive; optional. */
  dive_date?: string;
  /** Maximum depth in metres; optional. */
  max_depth_m?: number;
  /** "public", or "private" for a post only its author can see. */
  visibility: "public" | "private";
  /** Photos already uploaded with uploadPhoto. */
  photos: UploadedPhoto[];
};

/**
 * @brief A user account.
 */
export type User = {
  /** User id. */
  id: number;
  /** Email address used to log in. */
  email: string;
  /** Display name. */
  nickname: string;
};

/**
 * @brief Result of a successful login or registration.
 */
export type Session = {
  /** Login token, sent as a Bearer token on later requests. */
  token: string;
  /** The logged-in user. */
  user: User;
};

/**
 * @brief Error thrown when a backend or object-storage request fails; `status` holds the HTTP status code.
 */
export class ApiError extends Error {
  /**
   * @brief Creates the error.
   *
   * @param message Message shown to the user.
   * @param status HTTP status code of the failed response; 0 when no response was received.
   */
  constructor(
    message: string,
    readonly status: number,
  ) {
    super(message);
  }
}

// ---- Login token ----

/**
 * @brief localStorage key under which the login token is kept.
 */
const TOKEN_KEY = "divingmap.token";

/**
 * @brief The current login token, initialised from localStorage; null when not logged in.
 */
let token: string | null = localStorage.getItem(TOKEN_KEY);
/**
 * @brief Callback run when the session expires; set through setSessionExpiredHandler.
 */
let onSessionExpired: () => void = () => {
  // Nothing to do until a handler is installed.
};

/**
 * @brief Tells whether a login token is currently held.
 *
 * @returns True when a token is stored; it has not necessarily been confirmed as valid.
 */
export function hasToken(): boolean {
  return token !== null;
}

/**
 * @brief Sets or clears the login token, both in memory and in localStorage.
 *
 * @param value The new token, or null to clear it.
 */
export function setToken(value: string | null): void {
  token = value;
  if (value === null) {
    localStorage.removeItem(TOKEN_KEY);
  } else {
    localStorage.setItem(TOKEN_KEY, value);
  }
}

/**
 * @brief Registers the callback run when a request that carried the token receives 401.
 *
 * That happens when the token has expired or the backend restarted with a different key.
 *
 * @param handler The callback; it replaces any callback registered before.
 */
export function setSessionExpiredHandler(handler: () => void): void {
  onSessionExpired = handler;
}

// ---- Request wrapper ----

/**
 * @brief Extracts an error message from a failed response.
 *
 * @param response The failed response.
 * @returns The `error` string of the JSON body when there is one, otherwise a generic message with the HTTP
 * status.
 */
async function readError(response: Response): Promise<string> {
  try {
    const body = (await response.json()) as { error?: unknown } | null;
    if (typeof body?.error === "string") {
      return body.error;
    }
  } catch {
    // Not JSON (for example the error page the proxy returns when the backend is not running): use the
    // generic message below.
  }
  return `请求失败（HTTP ${response.status}）`;
}

/**
 * @brief Calls a backend endpoint: attaches the login token and turns error responses into ApiError.
 *
 * Optional modules (such as video/) use it as well.
 *
 * @typeParam T Type of the parsed JSON response body.
 * @param path Request URL, normally a relative /api/... path.
 * @param options.method HTTP method; GET when omitted.
 * @param options.body Value sent as the JSON request body; no body is sent when undefined.
 * @param options.signal Aborts the request.
 * @returns The parsed JSON body of a successful response.
 * @throws ApiError When the response status is not in the 2xx range.
 * @remarks On a 401 for a request that carried a token which is still the current one, the token is cleared
 * and the session-expired handler is run before the error is thrown.
 */
export async function request<T>(
  path: string,
  options: { method?: string; body?: unknown; signal?: AbortSignal } = {},
): Promise<T> {
  const sentToken = token;
  const headers: Record<string, string> = {};
  if (sentToken) {
    headers.Authorization = `Bearer ${sentToken}`;
  }
  if (options.body !== undefined) {
    headers["Content-Type"] = "application/json";
  }

  const response = await fetch(path, {
    method: options.method ?? "GET",
    headers,
    body: options.body === undefined ? undefined : JSON.stringify(options.body),
    signal: options.signal,
  });

  if (!response.ok) {
    // Only "sent a token and was rejected" counts as an expired session; a wrong password at login is also a
    // 401, but no token is sent then.
    if (response.status === 401 && sentToken && sentToken === token) {
      setToken(null);
      onSessionExpired();
    }
    throw new ApiError(await readError(response), response.status);
  }
  // The caller names the shape it expects; the response is trusted to match the API contract.
  return (await response.json()) as T;
}

// ---- Dive sites ----

/**
 * @brief Wraps any longitude into [-180, 180).
 *
 * @param lng Longitude in degrees, possibly outside ±180.
 * @returns The equivalent longitude in [-180, 180).
 */
function wrapLongitude(lng: number): number {
  return ((((lng + 180) % 360) + 360) % 360) - 180;
}

/**
 * @brief Limits a value to a range.
 *
 * @param value The value.
 * @param min Lower bound.
 * @param max Upper bound.
 * @returns `value`, or the nearer bound when it lies outside [min, max].
 */
function clamp(value: number, min: number, max: number): number {
  return Math.min(Math.max(value, min), max);
}

/**
 * @brief Converts a map viewport into the bbox the backend accepts.
 *
 * The map can be dragged sideways without limit, so the viewport's longitudes may lie beyond ±180 or even
 * span more than a full turn.
 *
 * @param west Western edge of the viewport, in degrees.
 * @param south Southern edge, in degrees.
 * @param east Eastern edge, in degrees.
 * @param north Northern edge, in degrees.
 * @param padding Fraction by which each side is extended outwards; 0.5 adds half a viewport on every side.
 * @returns The bbox, rounded to 5 decimals: longitudes wrapped into [-180, 180), or exactly [-180, 180] when
 * the padded viewport spans 360° or more; latitudes clamped to [-90, 90].
 */
export function toBBox(
  west: number,
  south: number,
  east: number,
  north: number,
  padding = 0,
): BBox {
  const padX = (east - west) * padding;
  const padY = (north - south) * padding;
  west -= padX;
  east += padX;
  south -= padY;
  north += padY;

  const round = (value: number) => Math.round(value * 1e5) / 1e5;
  const [w, e] =
    east - west >= 360
      ? [-180, 180]
      : [wrapLongitude(west), wrapLongitude(east)];
  return [
    round(w),
    round(clamp(south, -90, 90)),
    round(e),
    round(clamp(north, -90, 90)),
  ];
}

/**
 * @brief A cluster produced by the backend: several dive sites in the same grid cell.
 */
export type ClusterProperties = {
  /** Number of sites in the cluster. */
  point_count: number;
  /** Total number of posts of the member sites. */
  post_count: number;
  /** Number of member sites counted as visited. */
  visited_count: number;
  /** West edge of the bounding box of the member sites; the next three fields are its other edges. */
  west: number;
  /** South edge of the members' bounding box. */
  south: number;
  /** East edge of the members' bounding box. */
  east: number;
  /** North edge of the members' bounding box. */
  north: number;
};

/**
 * @brief Features returned by the cluster endpoint: those with `point_count` are clusters, the rest are
 * single sites.
 */
export type SiteOrClusterCollection = FeatureCollection<
  Point,
  SiteProperties | ClusterProperties
>;

/**
 * @brief Fetches the dive sites in a viewport, clustered by the backend according to the zoom level.
 *
 * @param bbox Area to query.
 * @param zoom Map zoom level; it is rounded down to an integer because the backend's grid is defined per
 * integer level.
 * @param options.mineOnly When true, only sites the current user has visited are returned; requires login.
 * @param options.signal Aborts the request.
 * @returns A feature collection of single sites and clusters.
 * @throws ApiError When the backend rejects the request.
 */
export function fetchSiteClusters(
  bbox: BBox,
  zoom: number,
  options: { mineOnly?: boolean; signal?: AbortSignal } = {},
): Promise<SiteOrClusterCollection> {
  const mine = options.mineOnly ? "&mine=1" : "";
  return request(
    `/api/sites/clusters?bbox=${bbox.join(",")}&zoom=${Math.floor(zoom)}${mine}`,
    { signal: options.signal },
  );
}

/**
 * @brief Creates a dive site (POST /api/sites).
 *
 * @param site Name, position and optional country of the new site.
 * @returns The created site as a GeoJSON feature.
 * @throws ApiError When the backend rejects the request.
 */
export function createSite(site: NewSite): Promise<SiteFeature> {
  return request("/api/sites", { method: "POST", body: site });
}

/**
 * @brief Deletes a dive site (DELETE /api/sites/{id}).
 *
 * @param siteId Id of the site.
 * @returns The backend's `{ deleted }` answer.
 * @throws ApiError When the backend rejects the request, for example because the site is no longer deletable.
 */
export function deleteSite(siteId: number): Promise<{ deleted: boolean }> {
  return request(`/api/sites/${siteId}`, { method: "DELETE" });
}

/**
 * @brief Marks a site as visited by the current user or removes the mark (PUT or DELETE
 * /api/sites/{id}/visit).
 *
 * @param siteId Id of the site.
 * @param visited True to mark the site as visited, false to remove the mark.
 * @returns The resulting visited state as reported by the backend.
 * @throws ApiError When the backend rejects the request.
 */
export function setVisited(
  siteId: number,
  visited: boolean,
): Promise<{ visited: boolean }> {
  return request(`/api/sites/${siteId}/visit`, {
    method: visited ? "PUT" : "DELETE",
  });
}

// ---- Posts ----

/**
 * @brief Fetches the posts of a dive site (GET /api/sites/{id}/posts).
 *
 * @param siteId Id of the site.
 * @param signal Aborts the request.
 * @returns The posts the current user is allowed to see.
 * @throws ApiError When the backend rejects the request.
 */
export async function fetchSitePosts(
  siteId: number,
  signal?: AbortSignal,
): Promise<Post[]> {
  const body = await request<{ posts: Post[] }>(`/api/sites/${siteId}/posts`, {
    signal,
  });
  return body.posts;
}

/**
 * @brief One entry of Discover: a site the user has not visited and its latest few public posts.
 */
export type Discovery = {
  /** The site. */
  site: SiteFeature;
  /** Its latest few public posts. */
  posts: Post[];
};

/**
 * @brief Fetches a few random dive sites that have posts and that the current user has not visited.
 *
 * @param exclude Ids of sites already seen that this call would like to avoid; the backend returns them again
 * only when there are not enough other sites.
 * @param signal Aborts the request.
 * @returns The discovered sites with their posts.
 * @throws ApiError When the backend rejects the request.
 */
export async function fetchDiscoveries(
  exclude: number[] = [],
  signal?: AbortSignal,
): Promise<Discovery[]> {
  const query = exclude.length > 0 ? `?exclude=${exclude.join(",")}` : "";
  const body = await request<{ sites: Discovery[] }>(`/api/discover${query}`, {
    signal,
  });
  return body.sites;
}

/**
 * @brief Creates a post (POST /api/posts).
 *
 * @param post Content of the post, including the already uploaded photos.
 * @returns The created post.
 * @throws ApiError When the backend rejects the request.
 */
export function createPost(post: NewPost): Promise<Post> {
  return request("/api/posts", { method: "POST", body: post });
}

/**
 * @brief Deletes a post (DELETE /api/posts/{id}).
 *
 * @param postId Id of the post.
 * @returns The backend's `{ deleted }` answer.
 * @throws ApiError When the backend rejects the request.
 */
export function deletePost(postId: number): Promise<{ deleted: boolean }> {
  return request(`/api/posts/${postId}`, { method: "DELETE" });
}

/**
 * @brief Uploads one photo: asks the backend for a presigned URL, then the browser PUTs the file straight to
 * object storage.
 *
 * The file content does not pass through the backend.
 *
 * @param file The image file; its MIME type is sent as the content type.
 * @returns The storage key and the pixel size of the image, for use in NewPost.photos.
 * @throws ApiError When the presign request fails or object storage answers the PUT with a non-2xx status.
 * @throws If the browser cannot decode the image (rejection from createImageBitmap).
 */
export async function uploadPhoto(file: File): Promise<UploadedPhoto> {
  const { key, upload_url } = await request<{ key: string; upload_url: string }>(
    "/api/uploads/presign",
    { method: "POST", body: { content_type: file.type } },
  );

  const response = await fetch(upload_url, {
    method: "PUT",
    headers: { "Content-Type": file.type },
    body: file,
  });
  if (!response.ok) {
    throw new ApiError(`照片上传失败（HTTP ${response.status}）`, response.status);
  }

  // Record the image size so that, when the photo is displayed, the browser can reserve its space before the
  // image has loaded.
  const bitmap = await createImageBitmap(file);
  const size = { width: bitmap.width, height: bitmap.height };
  bitmap.close();
  return { key, ...size };
}

// ---- Accounts ----

/**
 * @brief Registers an account (POST /api/auth/register).
 *
 * @param email Email address.
 * @param password Password.
 * @param nickname Display name; an empty string is left out of the request.
 * @returns The session of the new account.
 * @throws ApiError When the backend rejects the registration.
 */
export function register(
  email: string,
  password: string,
  nickname: string,
): Promise<Session> {
  return request("/api/auth/register", {
    method: "POST",
    body: { email, password, nickname: nickname || undefined },
  });
}

/**
 * @brief Logs in (POST /api/auth/login).
 *
 * @param email Email address.
 * @param password Password.
 * @returns The session.
 * @throws ApiError When the backend rejects the credentials (401) or the request otherwise fails.
 */
export function login(email: string, password: string): Promise<Session> {
  return request("/api/auth/login", {
    method: "POST",
    body: { email, password },
  });
}

/**
 * @brief The few numbers shown in the user's profile.
 */
export type UserStats = {
  /** Number of sites the user has marked as visited. */
  visited_sites: number;
  /** Number of posts the user has written. */
  posts: number;
  /** Number of sites the user has created. */
  created_sites: number;
};

/**
 * @brief Fetches the current user's statistics (GET /api/auth/me/stats).
 *
 * @param signal Aborts the request.
 * @returns The statistics.
 * @throws ApiError When the backend rejects the request, for example when not logged in.
 */
export function fetchUserStats(signal?: AbortSignal): Promise<UserStats> {
  return request("/api/auth/me/stats", { signal });
}

/**
 * @brief Fetches the user the stored token belongs to (GET /api/auth/me).
 *
 * @param signal Aborts the request.
 * @returns The current user.
 * @throws ApiError When the backend rejects the request, for example because the token is no longer valid.
 */
export function fetchCurrentUser(signal?: AbortSignal): Promise<User> {
  return request("/api/auth/me", { signal });
}
