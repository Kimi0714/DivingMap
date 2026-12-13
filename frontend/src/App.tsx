/**
 * @file App.tsx
 * @brief Root component: wires up the context providers and the page layout.
 */

import { AccountMenu } from "./AccountMenu";
import { AuthProvider } from "./auth";
import { FeaturesProvider } from "./features";
import { MapView } from "./MapView";

/**
 * @brief Root component: sets up the providers and lays out the page header and the map.
 *
 * @returns FeaturesProvider > AuthProvider > the page: a header (logo and AccountMenu) above the MapView.
 */
export function App() {
  return (
    // FeaturesProvider asks the backend at startup which optional features (such as video) it supports; the
    // components inside it use the answer to decide what to show.
    <FeaturesProvider>
      <AuthProvider>
        <div className="app">
          <header className="app-header">
            {/* The logo is a line drawing of a diver heading down: "Diving" is the head, twin tanks, body and
                fin; in "MAP" below, M and A are a rolling seabed and P is a pennant marking a dive site. */}
            <h1 className="app-logo">
              <img src="/brand/diving-map-logo-dark.svg" alt="Diving Map" />
            </h1>
            <div className="app-header-right">
              <AccountMenu />
            </div>
          </header>
          <MapView />
        </div>
      </AuthProvider>
    </FeaturesProvider>
  );
}
