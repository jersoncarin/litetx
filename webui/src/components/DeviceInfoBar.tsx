import { LtxLiveStatus } from '../msp/litetxEngine';
import { PageId } from '../lib/types';
import { MenuBar } from './MenuBar';
import { LinkStatus } from './LinkStatus';
import { BrandLogo } from './BrandLogo';

interface DeviceInfoBarProps {
  connected: boolean;
  status: LtxLiveStatus | null;
  activePage: PageId;
  setActivePage: (page: PageId) => void;
}

/* Top status and navigation bar */
export function DeviceInfoBar({ connected, status, activePage, setActivePage }: DeviceInfoBarProps) {
  return (
    <div id="device-info-bar">
      <div className="logo-section">
        <BrandLogo />
      </div>

      {connected && <MenuBar activePage={activePage} setActivePage={setActivePage} />}

      <LinkStatus connected={connected} status={status} />
    </div>
  );
}
