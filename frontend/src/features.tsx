/**
 * @file features.tsx
 * @brief Optional-feature detection: asks the backend which optional features it was built with.
 *
 * FeaturesProvider performs the request once at page start; components read the result with useFeatures and
 * show or hide the optional UI (currently only video) accordingly.
 */

import {
  createContext,
  type ReactNode,
  useContext,
  useEffect,
  useState,
} from "react";

/**
 * @brief The optional features compiled into the backend.
 */
export type Features = {
  /** Video: upload, poster, preview and playback. Corresponds to the backend's `scons video=1`. */
  video: boolean;
};

/**
 * @brief Feature set with every optional feature off.
 *
 * Used before the backend has answered and when it cannot be reached: it is better for an optional feature to
 * appear a little late than to be shown and not work.
 */
const NO_FEATURES: Features = { video: false };

/**
 * @brief Context carrying the detected features; defaults to NO_FEATURES.
 */
const FeaturesContext = createContext<Features>(NO_FEATURES);

/**
 * @brief Fetches the optional-feature list from GET /api/health.
 *
 * @param signal Aborts the request.
 * @returns The features; `video` is true only when the response body has `features.video === true`.
 * @throws If the request fails (network error or abort) or the response body is not JSON.
 * @remarks The HTTP status is deliberately not checked; see the comment in the body.
 */
async function fetchFeatures(signal: AbortSignal): Promise<Features> {
  const response = await fetch("/api/health", { signal });
  // When the database is unreachable this endpoint returns 503, but the response still carries the feature
  // list, so the status code is not checked.
  const body = (await response.json()) as {
    features?: Partial<Features>;
  } | null;
  return { video: body?.features?.video === true };
}

/**
 * @brief Asks the backend once at page start which optional features exist; child components read the answer
 * through useFeatures.
 *
 * @param props.children Components that may call useFeatures.
 * @returns The context provider wrapping the children.
 * @remarks Until the answer arrives, and if the request fails, the provided value is NO_FEATURES.
 */
export function FeaturesProvider({ children }: { children: ReactNode }) {
  const [features, setFeatures] = useState(NO_FEATURES);

  useEffect(() => {
    const controller = new AbortController();
    fetchFeatures(controller.signal)
      .then(setFeatures)
      .catch(() => {
        // The backend is not running, or it is an old version without this field: stay at "no features".
      });
    return () => controller.abort();
  }, []);

  return (
    <FeaturesContext.Provider value={features}>
      {children}
    </FeaturesContext.Provider>
  );
}

/**
 * @brief Hook that returns the optional features the backend supports.
 *
 * @returns The value from the enclosing FeaturesProvider, or NO_FEATURES when there is none.
 */
export function useFeatures(): Features {
  return useContext(FeaturesContext);
}
