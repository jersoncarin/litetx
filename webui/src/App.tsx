import { useEffect, useState } from 'react';
import { createPortal } from 'react-dom';
import { useRadio } from './hooks/useRadio';
import { DeviceInfoBar } from './components/DeviceInfoBar';
import { ConnectCard } from './components/ConnectCard';
import { RadioHeader } from './components/RadioHeader';
import { NoticeBanner } from './components/NoticeBanner';
import { ChannelsPage } from './pages/ChannelsPage';
import { ModelsPage } from './pages/ModelsPage';
import { InputsPage } from './pages/InputsPage';
import { MixerPage } from './pages/MixerPage';
import { WingMixPage } from './pages/WingMixPage';
import { OutputsPage } from './pages/OutputsPage';
import { SwitchesPage } from './pages/SwitchesPage';
import { SpecialFnPage } from './pages/SpecialFnPage';
import { AppVersion } from './components/AppVersion';
import { WarningBanner } from './components/WarningBanner';
import { CurvesPage } from './pages/CurvesPage';
import { ElrsPage } from './pages/ElrsPage';
import { TelemetryPage } from './pages/TelemetryPage';
import { SystemPage } from './pages/SystemPage';
import { SideTabs } from './components/SideTabs';
import { StartupWarningsPanel } from './components/StartupWarningsPanel';
import { LogicalSwitchesPanel } from './components/LogicalSwitchesPanel';
import { FinderPanel } from './components/FinderPanel';
import { FirmwareFlasher } from './components/FirmwareFlasher';
import { Walkthrough } from './components/Walkthrough';
import { markWalkthroughSeen, walkthroughSeen } from './walkthroughSteps';

export function App() {
  const {
    connected,
    connecting,
    activePage,
    setActivePage,
    connectError,
    notice,
    setNotice,
    status,
    globalCfg,
    modelCfg,
    modelNames,
    elrsLua,
    telemetry,
    setTelemetry,
    fwVersion,
    boardTarget,
    cmdModalField,
    setCmdModalField,
    calSaving,
    mspLog,
    sendMspV2,
    syncAllFromFirmware,
    clearElrsModalTimers,
    handleDisconnect,
    handleConnectWebSerial,
    pushModelUpdate,
    pushGlobalUpdate,
    handleCalibrationSave,
    handleSaveFlash,
    writeElrsParam,
    reloadElrsParams,
    startElrsCommand,
    confirmElrsCommand,
    cancelElrsCommand,
    cancelCalibration,
    togglePassthrough,
  } = useRadio();

  // Lives here (not in CurvesPage) so the selected curve survives switching pages
  const [selectedCurve, setSelectedCurve] = useState<number>(0);
  const [flasherOpen, setFlasherOpen] = useState<boolean>(false);
  const [flasherNotice, setFlasherNotice] = useState<string>('');
  const [walkthroughOpen, setWalkthroughOpen] = useState<boolean>(false);
  const walkthroughVisible = walkthroughOpen && connected;

  /* Start the walkthrough once per browser on the first connection. A disconnect closes it
   * without a restart; the header Walkthrough button opens it again later. */
  useEffect(() => {
    if (!connected) {
      setWalkthroughOpen(false);
      return;
    }
    if (!walkthroughSeen()) {
      markWalkthroughSeen();
      setWalkthroughOpen(true);
    }
  }, [connected]);

  /* The walkthrough is portaled into <body>, so making #root inert leaves only its card reachable. */
  useEffect(() => {
    const appRoot = document.getElementById('root');
    if (!appRoot || !walkthroughVisible) return;
    appRoot.setAttribute('inert', '');
    return () => appRoot.removeAttribute('inert');
  }, [walkthroughVisible]);

  const handleEnterDfuFlasher = (msg?: string) => {
    setFlasherNotice(msg ?? '');
    setFlasherOpen(true);
    handleDisconnect();
  };

  return (
    <div>
      <AppVersion />
      <DeviceInfoBar connected={connected} status={status} activePage={activePage} setActivePage={setActivePage} />

      {/* Main Content */}
      <div className="main-flex-root">
        {!connected ? (
          flasherOpen ? (
            <div className="center-wrapper">
              <div className="card flasher-card">
                <FirmwareFlasher
                  initialNotice={flasherNotice}
                  onBack={() => {
                    setFlasherOpen(false);
                    setFlasherNotice('');
                  }}
                />
              </div>
            </div>
          ) : (
            <ConnectCard
              connecting={connecting}
              connectError={connectError}
              handleConnectWebSerial={handleConnectWebSerial}
              onOpenFlasher={() => {
                setFlasherNotice('');
                setFlasherOpen(true);
              }}
            />
          )
        ) : (
          <div className="comm-container">
            <RadioHeader
              status={status}
              modelCfg={modelCfg}
              fwVersion={fwVersion}
              handleSaveFlash={handleSaveFlash}
              handleDisconnect={handleDisconnect}
              onStartWalkthrough={() => setWalkthroughOpen(true)}
            />

            {notice && <NoticeBanner notice={notice} setNotice={setNotice} />}
            <WarningBanner status={status} />

            <SideTabs activePage={activePage} setActivePage={setActivePage}>
              {activePage === 'channels' && status && (
                <ChannelsPage status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {activePage === 'models' && modelCfg && status && (
                <ModelsPage
                  status={status}
                  modelCfg={modelCfg}
                  modelNames={modelNames}
                  pushModelUpdate={pushModelUpdate}
                  sendMspV2={sendMspV2}
                  syncAllFromFirmware={syncAllFromFirmware}
                  setNotice={setNotice}
                />
              )}

              {activePage === 'inputs' && modelCfg && (
                <InputsPage status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {activePage === 'mixer' && modelCfg && (
                <MixerPage status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {activePage === 'wingmix' && modelCfg && globalCfg && status && (
                <WingMixPage
                  status={status}
                  globalCfg={globalCfg}
                  modelCfg={modelCfg}
                  pushModelUpdate={pushModelUpdate}
                  setNotice={setNotice}
                />
              )}

              {activePage === 'outputs' && modelCfg && status && (
                <OutputsPage status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {(activePage === 'switches' || activePage === 'buttons') && modelCfg && globalCfg && (
                <SwitchesPage
                  section={activePage}
                  modelCfg={modelCfg}
                  globalCfg={globalCfg}
                  pushModelUpdate={pushModelUpdate}
                  pushGlobalUpdate={pushGlobalUpdate}
                />
              )}

              {activePage === 'logical' && modelCfg && (
                <LogicalSwitchesPanel status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {activePage === 'warnings' && modelCfg && (
                <div className="section-narrow">
                  <StartupWarningsPanel modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
                </div>
              )}

              {activePage === 'specialfn' && modelCfg && (
                <SpecialFnPage status={status} modelCfg={modelCfg} pushModelUpdate={pushModelUpdate} />
              )}

              {activePage === 'curves' && modelCfg && (
                <CurvesPage
                  modelCfg={modelCfg}
                  selectedCurve={selectedCurve}
                  setSelectedCurve={setSelectedCurve}
                  pushModelUpdate={pushModelUpdate}
                />
              )}

              {activePage === 'elrs' && globalCfg && modelCfg && (
                <ElrsPage
                  globalCfg={globalCfg}
                  modelCfg={modelCfg}
                  elrsLua={elrsLua}
                  cmdModalField={cmdModalField}
                  setCmdModalField={setCmdModalField}
                  clearElrsModalTimers={clearElrsModalTimers}
                  pushGlobalUpdate={pushGlobalUpdate}
                  pushModelUpdate={pushModelUpdate}
                  reloadElrsParams={reloadElrsParams}
                  writeElrsParam={writeElrsParam}
                  startElrsCommand={startElrsCommand}
                  confirmElrsCommand={confirmElrsCommand}
                  cancelElrsCommand={cancelElrsCommand}
                />
              )}

              {activePage === 'finder' && globalCfg && status && (
                <div className="section-narrow">
                  <FinderPanel
                    status={status}
                    globalCfg={globalCfg}
                    pushGlobalUpdate={pushGlobalUpdate}
                    sendMspV2={sendMspV2}
                    setNotice={setNotice}
                  />
                </div>
              )}

              {activePage === 'telemetry' && status && (
                <TelemetryPage
                  status={status}
                  telemetry={telemetry}
                  elrsSwVer={elrsLua?.swVer}
                  setTelemetry={setTelemetry}
                  sendMspV2={sendMspV2}
                />
              )}

              {(activePage === 'sound' ||
                activePage === 'calibration' ||
                activePage === 'alarms' ||
                activePage === 'tools' ||
                activePage === 'log') &&
                globalCfg &&
                status && (
                  <SystemPage
                    section={activePage}
                    status={status}
                    globalCfg={globalCfg}
                    fwVersion={fwVersion}
                    boardTarget={boardTarget}
                    stickMode={modelCfg?.stickMode ?? 2}
                    calSaving={calSaving}
                    mspLog={mspLog}
                    pushGlobalUpdate={pushGlobalUpdate}
                    handleCalibrationSave={handleCalibrationSave}
                    cancelCalibration={cancelCalibration}
                    togglePassthrough={togglePassthrough}
                    sendMspV2={sendMspV2}
                    syncAllFromFirmware={syncAllFromFirmware}
                    setNotice={setNotice}
                    onEnterDfuFlasher={handleEnterDfuFlasher}
                  />
                )}
            </SideTabs>
          </div>
        )}
      </div>

      {walkthroughVisible &&
        createPortal(
          <Walkthrough activePage={activePage} onNavigate={setActivePage} onClose={() => setWalkthroughOpen(false)} />,
          document.body,
        )}
    </div>
  );
}
