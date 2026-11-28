import { APP_VERSION } from '../lib/constants';

/* Displays the WebUI version in the bottom-right corner. */
export function AppVersion() {
  return <div className="app-version">Version {APP_VERSION}</div>;
}
