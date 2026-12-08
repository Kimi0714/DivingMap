/**
 * @file AuthDialog.tsx
 * @brief Modal dialog for logging in or registering an account.
 */

import { type FormEvent, useState } from "react";

import { login, register, type Session } from "./api";

/**
 * @brief Props of AuthDialog.
 */
type Props = {
  /** Called with the new session after a successful login or registration. */
  onSession: (session: Session) => void;
  /** Called when the user clicks the backdrop outside the form. */
  onClose: () => void;
};

/**
 * @brief Login / registration dialog; a link in the form switches between the two modes.
 *
 * @param props.onSession Called with the new session after a successful login or registration.
 * @param props.onClose Called when the user clicks the backdrop outside the form.
 * @returns The backdrop with the form inside it.
 * @remarks Register mode adds an optional nickname field (trimmed before it is sent) and requires a password
 * of at least 8 characters. A failed request shows its error message in the form.
 */
export function AuthDialog({ onSession, onClose }: Props) {
  const [mode, setMode] = useState<"login" | "register">("login");
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [nickname, setNickname] = useState("");
  const [submitting, setSubmitting] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const registering = mode === "register";

  // Calls register or login depending on the mode and hands the session to the parent. On failure the message
  // is shown and the submit button is enabled again; on success `submitting` stays true and the parent is
  // expected to close the dialog.
  async function handleSubmit(event: FormEvent) {
    event.preventDefault();
    setSubmitting(true);
    setError(null);
    try {
      onSession(
        registering
          ? await register(email, password, nickname.trim())
          : await login(email, password),
      );
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "操作失败");
      setSubmitting(false);
    }
  }

  return (
    <div className="dialog-backdrop" onClick={onClose}>
      <form
        className="dialog"
        onSubmit={handleSubmit}
        onClick={(event) => event.stopPropagation()}
      >
        <h2>{registering ? "注册" : "登录"}</h2>
        <label>
          邮箱
          <input
            type="email"
            value={email}
            onChange={(event) => setEmail(event.target.value)}
            autoComplete="email"
            autoFocus
            required
          />
        </label>
        <label>
          密码
          <input
            type="password"
            value={password}
            onChange={(event) => setPassword(event.target.value)}
            autoComplete={registering ? "new-password" : "current-password"}
            minLength={registering ? 8 : undefined}
            maxLength={128}
            required
          />
        </label>
        {registering && (
          <label>
            昵称（可选）
            <input
              value={nickname}
              onChange={(event) => setNickname(event.target.value)}
              maxLength={40}
              autoComplete="nickname"
            />
          </label>
        )}
        {error && <p className="form-error">{error}</p>}
        <div className="form-actions">
          <button
            type="button"
            className="link"
            onClick={() => {
              setMode(registering ? "login" : "register");
              setError(null);
            }}
          >
            {registering ? "已有账号？去登录" : "没有账号？去注册"}
          </button>
          <button type="submit" className="primary" disabled={submitting}>
            {submitting ? "请稍候…" : registering ? "注册" : "登录"}
          </button>
        </div>
      </form>
    </div>
  );
}
