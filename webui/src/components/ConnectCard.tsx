import { BrandLogo } from './BrandLogo';

interface ConnectCardProps {
  connecting: boolean;
  connectError: string;
  handleConnectWebSerial: () => void;
  onOpenFlasher: () => void;
}

/* Shown while disconnected: WebSerial connect, firmware flasher and error */
export function ConnectCard({ connecting, connectError, handleConnectWebSerial, onOpenFlasher }: ConnectCardProps) {
  return (
    <div className="center-wrapper">
      <div className="card">
        <BrandLogo variant="card" />

        <div className="connect-field">
          <span className="connect-label">COM Port</span>
          <span className="connect-desc">
            Click Connect, then pick your radio&apos;s COM port in the list the browser opens. The radio must be on in
            VCP mode (hold M while switching on).
          </span>
        </div>

        <button className="connect-btn" disabled={connecting} onClick={handleConnectWebSerial}>
          {connecting ? 'Connecting...' : 'Connect'}
        </button>

        <button className="connect-btn flasher-open-btn" disabled={connecting} onClick={onOpenFlasher}>
          Firmware Flasher
        </button>

        <div className="connect-status">{connecting ? 'Connecting...' : 'Disconnected'}</div>

        {connectError && (
          <div className="connect-error" role="alert">
            <strong>Connection failed</strong>
            <span>{connectError}</span>
          </div>
        )}
      </div>
    </div>
  );
}
