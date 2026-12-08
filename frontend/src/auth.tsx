/**
 * @file auth.tsx
 * @brief Login state: the AuthProvider context provider and the useAuth hook.
 *
 * The provider holds the current user, restores the session from the locally stored token on page load, and
 * owns the login dialog. The token itself is stored by the api module.
 */

import {
  createContext,
  type ReactNode,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useState,
} from "react";

import * as api from "./api";
import { AuthDialog } from "./AuthDialog";

/**
 * @brief Value exposed by the auth context through useAuth.
 */
type AuthContextValue = {
  /** The logged-in user; null when not logged in or while the login state is still being confirmed. */
  user: api.User | null;
  /** Opens the login dialog. */
  promptLogin: () => void;
  /** Logs out: clears the stored token and sets `user` to null. */
  logout: () => void;
};

/**
 * @brief Context carrying the auth state; null outside an AuthProvider.
 */
const AuthContext = createContext<AuthContextValue | null>(null);

/**
 * @brief Hook that returns the current auth state and actions.
 *
 * @returns The value provided by the enclosing AuthProvider.
 * @throws Error if called outside an AuthProvider.
 */
export function useAuth(): AuthContextValue {
  const value = useContext(AuthContext);
  if (!value) {
    throw new Error("useAuth 必须在 AuthProvider 内使用");
  }
  return value;
}

/**
 * @brief Provides the auth state to its subtree and renders the login dialog while it is requested.
 *
 * @param props.children Components that may call useAuth.
 * @returns The context provider wrapping the children, plus the AuthDialog while it is open.
 * @remarks On mount it registers a session-expired handler with the api module that sets the user to null
 * and, if a token is stored locally, asks the backend for the current user.
 * @see AuthDialog
 */
export function AuthProvider({ children }: { children: ReactNode }) {
  const [user, setUser] = useState<api.User | null>(null);
  const [dialogOpen, setDialogOpen] = useState(false);

  // On page load, if a token is stored locally, ask the backend to confirm it is still valid and fetch the
  // user's details.
  useEffect(() => {
    api.setSessionExpiredHandler(() => setUser(null));
    if (!api.hasToken()) {
      return;
    }
    const controller = new AbortController();
    api
      .fetchCurrentUser(controller.signal)
      .then(setUser)
      .catch(() => {
        // If the token is no longer valid, the api module has already cleared it; on a network error, keep
        // showing the logged-out state and try again on the next page reload.
      });
    return () => controller.abort();
  }, []);

  // Called by AuthDialog after a successful login or registration: store the token, set the user, close the
  // dialog.
  const handleSession = useCallback((session: api.Session) => {
    api.setToken(session.token);
    setUser(session.user);
    setDialogOpen(false);
  }, []);

  const value = useMemo<AuthContextValue>(
    () => ({
      user,
      promptLogin: () => setDialogOpen(true),
      logout: () => {
        api.setToken(null);
        setUser(null);
      },
    }),
    [user],
  );

  return (
    <AuthContext.Provider value={value}>
      {children}
      {dialogOpen && (
        <AuthDialog
          onSession={handleSession}
          onClose={() => setDialogOpen(false)}
        />
      )}
    </AuthContext.Provider>
  );
}
