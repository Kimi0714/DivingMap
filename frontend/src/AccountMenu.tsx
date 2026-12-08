/**
 * @file AccountMenu.tsx
 * @brief Account control in the page header: a login button, or an avatar that opens a profile menu.
 */

import { useEffect, useRef, useState } from "react";

import { fetchUserStats, type UserStats } from "./api";
import { useAuth } from "./auth";

/**
 * @brief Computes an avatar background colour from a nickname.
 *
 * There is no avatar upload, so the avatar is the first character of the nickname on a background colour
 * computed from the nickname.
 *
 * @param name The nickname.
 * @returns An `hsl()` colour whose hue is a hash of the name; the same name always gives the same colour.
 */
function avatarColor(name: string): string {
  let hash = 0;
  for (const char of name) {
    hash = (hash * 31 + char.codePointAt(0)!) % 360;
  }
  // Saturation and lightness are fixed and only the hue varies: whatever colour comes out, white text stays
  // readable on it.
  return `hsl(${hash} 55% 42%)`;
}

/**
 * @brief Round avatar: the first character of the name on the name's colour.
 *
 * @param props.name The nickname.
 * @param props.large Renders the larger variant; false by default.
 * @returns The avatar element, hidden from assistive technology.
 */
function Avatar({ name, large = false }: { name: string; large?: boolean }) {
  return (
    <span
      className={large ? "avatar avatar-large" : "avatar"}
      style={{ background: avatarColor(name) }}
      aria-hidden="true"
    >
      {/* Take the first character by code point so that an emoji is not split in half. */}
      {Array.from(name)[0] ?? "?"}
    </span>
  );
}

/**
 * @brief Formats a statistic for display.
 *
 * @param value The number, or undefined while it has not been loaded.
 * @returns The number as a string, or an en dash as a placeholder.
 */
function formatCount(value: number | undefined): string {
  return value === undefined ? "–" : String(value);
}

/**
 * @brief Top-right corner of the page header: a login button when logged out; once logged in, a round avatar
 * that opens a menu with the profile and a logout item.
 *
 * @returns The login button, or the avatar button with the menu while it is open.
 * @remarks The menu closes on a click outside it and on Esc. The statistics are fetched each time it opens.
 */
export function AccountMenu() {
  const { user, promptLogin, logout } = useAuth();
  const [open, setOpen] = useState(false);
  const [stats, setStats] = useState<UserStats | null>(null);
  const rootRef = useRef<HTMLDivElement>(null);

  // Fetch the statistics again every time the menu opens: the visited sites and the post count change all the
  // time.
  useEffect(() => {
    if (!open) {
      return;
    }
    const controller = new AbortController();
    fetchUserStats(controller.signal)
      .then(setStats)
      .catch(() => {
        // If they cannot be fetched, keep showing the placeholders; logging out and the like are not
        // affected.
      });
    return () => controller.abort();
  }, [open]);

  // Close the menu on a click outside it or on Esc.
  useEffect(() => {
    if (!open) {
      return;
    }
    const handlePointerDown = (event: PointerEvent) => {
      if (!rootRef.current?.contains(event.target as Node)) {
        setOpen(false);
      }
    };
    const handleKeyDown = (event: KeyboardEvent) => {
      if (event.key === "Escape") {
        setOpen(false);
      }
    };
    document.addEventListener("pointerdown", handlePointerDown);
    document.addEventListener("keydown", handleKeyDown);
    return () => {
      document.removeEventListener("pointerdown", handlePointerDown);
      document.removeEventListener("keydown", handleKeyDown);
    };
  }, [open]);

  if (!user) {
    return (
      <button className="small" onClick={promptLogin}>
        登录
      </button>
    );
  }

  function handleLogout() {
    setOpen(false);
    setStats(null);
    logout();
  }

  return (
    <div className="account" ref={rootRef}>
      <button
        className="avatar"
        style={{ background: avatarColor(user.nickname) }}
        onClick={() => setOpen((value) => !value)}
        aria-label={`账号菜单：${user.nickname}`}
        aria-haspopup="menu"
        aria-expanded={open}
      >
        {Array.from(user.nickname)[0] ?? "?"}
      </button>

      {open && (
        <div className="account-menu" role="menu">
          <div className="account-identity">
            <Avatar name={user.nickname} large />
            <div className="account-identity-text">
              <div className="account-nickname">{user.nickname}</div>
              <div className="account-email">{user.email}</div>
            </div>
          </div>

          <dl className="account-stats">
            <div>
              <dt>去过</dt>
              <dd>{formatCount(stats?.visited_sites)}</dd>
            </div>
            <div>
              <dt>游记</dt>
              <dd>{formatCount(stats?.posts)}</dd>
            </div>
            <div>
              <dt>创建的潜点</dt>
              <dd>{formatCount(stats?.created_sites)}</dd>
            </div>
          </dl>

          <button
            className="account-menu-item"
            role="menuitem"
            onClick={handleLogout}
          >
            退出登录
          </button>
        </div>
      )}
    </div>
  );
}
