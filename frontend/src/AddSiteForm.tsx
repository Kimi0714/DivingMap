/**
 * @file AddSiteForm.tsx
 * @brief Form for naming and saving a new dive site at a position picked on the map.
 */

import { type FormEvent, useState } from "react";

import { createSite } from "./api";

/**
 * @brief Props of AddSiteForm.
 */
type Props = {
  /** Position picked on the map, in degrees. */
  location: { lng: number; lat: number };
  /** Called after the site has been created on the backend. */
  onCreated: () => void;
  /** Called when the user clicks the cancel button. */
  onCancel: () => void;
};

/**
 * @brief Form that creates a dive site at the given position.
 *
 * @param props.location Position picked on the map, in degrees.
 * @param props.onCreated Called after the site has been created on the backend.
 * @param props.onCancel Called when the user clicks the cancel button.
 * @returns The form: the coordinates (5 decimals), a required name field (at most 80 characters), and cancel
 * / save buttons.
 * @remarks Save is disabled while the request is running and while the name is blank. A failed request shows
 * its error message and leaves the form open.
 */
export function AddSiteForm({ location, onCreated, onCancel }: Props) {
  const [name, setName] = useState("");
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);

  async function handleSubmit(event: FormEvent) {
    event.preventDefault();
    setSaving(true);
    setError(null);
    try {
      await createSite({ name, lon: location.lng, lat: location.lat });
      onCreated();
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "保存失败");
      setSaving(false);
    }
  }

  return (
    <form className="sheet" onSubmit={handleSubmit}>
      <h2>新潜点</h2>
      <p className="sheet-meta">
        {location.lat.toFixed(5)}, {location.lng.toFixed(5)}
      </p>
      <label>
        名称
        <input
          value={name}
          onChange={(event) => setName(event.target.value)}
          maxLength={80}
          placeholder="例如：Goat Island"
          autoFocus
          required
        />
      </label>
      {error && <p className="form-error">{error}</p>}
      <div className="form-actions">
        <button type="button" onClick={onCancel} disabled={saving}>
          取消
        </button>
        <button type="submit" className="primary" disabled={saving || !name.trim()}>
          {saving ? "保存中…" : "保存"}
        </button>
      </div>
    </form>
  );
}
