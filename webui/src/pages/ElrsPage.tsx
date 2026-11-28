import React from 'react';
import {
  LtxGlobalConfig,
  LtxModelConfig,
  LtxElrsLuaState,
  LtxElrsField,
  MSP2_LTX_ELRS_CMD,
  elrsScanStateLabel,
  formatElrsSwVer,
  ELRS_SCAN_FAILED,
} from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { NumberInput } from '../components/NumberInput';
import { ElrsCommandModal } from '../components/ElrsCommandModal';
import { Radio } from '../hooks/useRadio';

interface ElrsPageProps {
  globalCfg: LtxGlobalConfig;
  modelCfg: LtxModelConfig;
  elrsLua: LtxElrsLuaState | null;
  cmdModalField: LtxElrsField | null;
  setCmdModalField: Radio['setCmdModalField'];
  clearElrsModalTimers: Radio['clearElrsModalTimers'];
  pushGlobalUpdate: Radio['pushGlobalUpdate'];
  pushModelUpdate: Radio['pushModelUpdate'];
  reloadElrsParams: Radio['reloadElrsParams'];
  writeElrsParam: Radio['writeElrsParam'];
  startElrsCommand: Radio['startElrsCommand'];
  cancelElrsCommand: Radio['cancelElrsCommand'];
  sendMspV2: Radio['sendMspV2'];
  setNotice: Radio['setNotice'];
}

/* Dynamic CRSF parameter page (0x28/0x29/0x2B/0x2C/0x2D) */
export function ElrsPage({
  globalCfg,
  modelCfg,
  elrsLua,
  cmdModalField,
  setCmdModalField,
  clearElrsModalTimers,
  pushGlobalUpdate,
  pushModelUpdate,
  reloadElrsParams,
  writeElrsParam,
  startElrsCommand,
  cancelElrsCommand,
  sendMspV2,
  setNotice,
}: ElrsPageProps) {
  const rfMode: 'off' | 'internal' = globalCfg.rfOff ? 'off' : 'internal';

  const triggerElrsCmd = async (cmd: 0 | 1) => {
    const label = cmd === 0 ? 'Bind' : 'Enable WiFi';
    const res = await sendMspV2(MSP2_LTX_ELRS_CMD, new Uint8Array([cmd]), true, `MSP2_LTX_ELRS_CMD_${label}`);
    if (res && res.ok) {
      setNotice(
        cmd === 0
          ? 'ELRS Bind started — power on your receiver in bind mode.'
          : 'ELRS WiFi started — connect to the ExpressLRS TX WiFi network (10.0.0.1).',
      );
    } else {
      setNotice(`Could not start ${label}. Make sure RF is ON and the ELRS module is responding.`);
    }
  };

  const selectRfModule = async (mode: 'off' | 'internal') => {
    clearElrsModalTimers();
    setCmdModalField(null);
    const ok = await pushGlobalUpdate({ ...globalCfg, rfOff: mode === 'off' });
    if (!ok) return;
    if (mode !== 'off') {
      await reloadElrsParams(0xee, 'CRSF_PING_0x28');
    }
  };

  const selectModelId = async (id: number) => {
    const next = clamp(id, 0, 63);
    if (next === modelCfg.crsfModelId) return;
    clearElrsModalTimers();
    setCmdModalField(null);
    await pushModelUpdate({ ...modelCfg, crsfModelId: next });
  };

  const renderDynamicField = (
    field: LtxElrsField,
    isChild = false,
    visited: Set<number> = new Set(),
  ): React.ReactNode => {
    if (visited.has(field.fieldId)) return null;
    const nextVisited = new Set(visited);
    nextVisited.add(field.fieldId);

    if (field.dataType === 0x0b) {
      // CRSF Folder (0x0B)
      const children = (elrsLua?.fields || []).filter(
        (f) => f.parentId === field.fieldId && !nextVisited.has(f.fieldId),
      );
      return (
        <div key={field.fieldId} style={{ marginTop: 12, marginBottom: 8 }}>
          <div
            style={{
              background: '#eaf1ff',
              color: '#3358e0',
              fontWeight: 700,
              padding: '10px 16px',
              borderRadius: 8,
              border: '1.5px solid #d0d7e6',
              marginBottom: 8,
            }}
          >
            {field.name}
          </div>
          <div style={{ paddingLeft: 18 }}>{children.map((ch) => renderDynamicField(ch, true, nextVisited))}</div>
        </div>
      );
    }

    const isNumericField = field.dataType === 0x00 || field.dataType === 0x01;
    const numTypeMin = field.dataType === 0x01 ? -128 : 0;
    const numTypeMax = field.dataType === 0x01 ? 127 : 255;
    const numLo = field.minVal <= field.maxVal ? clamp(field.minVal, numTypeMin, numTypeMax) : numTypeMin;
    const numHi = field.minVal <= field.maxVal ? clamp(field.maxVal, numTypeMin, numTypeMax) : numTypeMax;

    return (
      <div key={field.fieldId} className="setting-item" style={isChild ? { background: '#f7faff' } : undefined}>
        <span className="setting-label">{field.name}</span>
        <div className="setting-control">
          {isNumericField && (
            /* CRSF UINT8 (0x00) / INT8 (0x01) numeric parameter */
            <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
              <NumberInput
                min={numLo}
                max={numHi}
                value={field.value}
                commitOnBlur
                onCommit={(parsed) => {
                  writeElrsParam(field, clamp(parsed, numLo, numHi));
                }}
              />
              {field.unit && (
                <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>{field.unit}</span>
              )}
            </div>
          )}

          {field.dataType === 0x09 &&
            /* CRSF TEXT_SELECTION (0x09): options start at minVal when the list is trimmed to min..max */
            (() => {
              const offset =
                field.minVal > 0 &&
                field.maxVal >= field.minVal &&
                field.options.length === field.maxVal - field.minVal + 1
                  ? field.minVal
                  : 0;
              return (
                <select
                  value={field.value}
                  onChange={(e) => {
                    writeElrsParam(field, +e.target.value);
                  }}
                >
                  {field.options.map((opt, idx) => {
                    const wireVal = offset + idx;
                    if (!opt && (wireVal < field.minVal || wireVal > field.maxVal)) return null;
                    return (
                      <option key={wireVal} value={wireVal}>
                        {opt} {field.unit}
                      </option>
                    );
                  })}
                </select>
              );
            })()}

          {field.dataType === 0x0d && (
            /* CRSF COMMAND (0x0D) — opens the command dialog */
            <button className="small-btn" style={{ minWidth: 110 }} onClick={() => startElrsCommand(field)}>
              Start
            </button>
          )}

          {field.dataType === 0x0c && (
            /* CRSF INFO (0x0C) — read-only string from module */
            <span style={{ fontWeight: 600, color: '#475569' }}>{field.rawOptions}</span>
          )}
        </div>
      </div>
    );
  };

  const rootFields = (elrsLua?.fields || []).filter((f) => f.parentId === 0);
  const swVerStr = elrsLua ? formatElrsSwVer(elrsLua.swVer) : '';

  return (
    <div>
      <div className="section-header">
        <span className="comm-title">RF Module</span>
      </div>

      {/* RF on/off (global) and per-model Receiver / Model ID (CRSF 0x32, 0..63) */}
      <div className="panel-box" style={{ marginBottom: 18 }}>
        <div className="setting-item">
          <span className="setting-label">RF</span>
          <label className="ltx-switch">
            <input
              type="checkbox"
              role="switch"
              checked={rfMode === 'internal'}
              onChange={(e) => {
                selectRfModule(e.target.checked ? 'internal' : 'off');
              }}
            />
            <span className="ltx-switch-track" />
            <span className="ltx-switch-text">{rfMode === 'internal' ? 'ON' : 'OFF'}</span>
          </label>
        </div>

        <div className="setting-item">
          <span className="setting-label">Receiver / Model ID</span>
          <div className="setting-control">
            <NumberInput
              min={0}
              max={63}
              value={modelCfg.crsfModelId}
              commitOnBlur
              onCommit={(v) => {
                selectModelId(clamp(v, 0, 63));
              }}
            />
            <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>0..63</span>
          </div>
        </div>

        <div className="setting-item" style={{ marginBottom: 0 }}>
          <span className="setting-label">ELRS Actions</span>
          <div className="setting-control">
            <button
              type="button"
              className="small-btn"
              disabled={rfMode === 'off'}
              onClick={() => {
                triggerElrsCmd(0);
              }}
            >
              Bind
            </button>
            <button
              type="button"
              className="small-btn ghost"
              disabled={rfMode === 'off'}
              onClick={() => {
                triggerElrsCmd(1);
              }}
            >
              Enable WiFi
            </button>
          </div>
        </div>
      </div>

      {/* Card 2: Pure Dynamic ELRS Lua Parameters (Pulled via CRSF 0x29 / 0x2B) */}
      {rfMode === 'off' ? (
        <div
          className="panel-box"
          style={{
            textAlign: 'center',
            padding: '28px 16px',
            color: elrsLua?.scanState === ELRS_SCAN_FAILED ? '#dc2626' : '#64748b',
            fontWeight: 600,
          }}
        >
          {elrsLua?.scanState === ELRS_SCAN_FAILED
            ? 'ELRS module not responding — RF turned off after 5 retries. Turn RF ON to try again.'
            : 'RF Output Off'}
        </div>
      ) : (
        <div className="panel-box">
          <div className="section-header">
            <div style={{ display: 'flex', alignItems: 'center', flexWrap: 'wrap', gap: 8 }}>
              <span className="comm-title">{elrsLua?.deviceName || 'ELRS Lua'}</span>
              {swVerStr && (
                <span className="elrs-ver-badge" title="ExpressLRS firmware version">
                  {swVerStr}
                </span>
              )}
              {elrsLua && (
                <span style={{ fontSize: '0.86em', color: '#64748b', fontWeight: 600 }}>
                  ({elrsLua.loadedFields} / {elrsLua.totalFields})
                </span>
              )}
              {elrsLua &&
                elrsLua.scanState !== 3 &&
                (elrsLua.scanState === ELRS_SCAN_FAILED ||
                  elrsLua.totalFields === 0 ||
                  elrsLua.loadedFields < elrsLua.totalFields) && (
                  <span
                    style={{
                      marginLeft: 10,
                      fontSize: '0.82em',
                      fontWeight: 700,
                      color: elrsLua.scanState === ELRS_SCAN_FAILED ? '#dc2626' : '#64748b',
                    }}
                  >
                    {elrsScanStateLabel(elrsLua.scanState)}
                    {elrsLua.scanState === ELRS_SCAN_FAILED ? ' — check the module, then reload TX/RX Params' : ''}
                  </span>
                )}
            </div>

            <div style={{ display: 'flex', gap: 8 }}>
              <button
                className={`small-btn ${elrsLua?.targetAddr !== 0xec ? '' : 'ghost'}`}
                onClick={() => {
                  reloadElrsParams(0xee, 'CRSF_READ_TX_0xEE');
                }}
              >
                TX Params
              </button>
              <button
                className={`small-btn ${elrsLua?.targetAddr === 0xec ? '' : 'ghost'}`}
                onClick={() => {
                  reloadElrsParams(0xec, 'CRSF_READ_RX_0xEC');
                }}
              >
                RX Params
              </button>
              <button
                className="small-btn ghost"
                onClick={() => {
                  reloadElrsParams(elrsLua?.targetAddr || 0xee, 'CRSF_RELOAD_0x28');
                }}
              >
                Refresh
              </button>
            </div>
          </div>

          {rootFields.map((f) => renderDynamicField(f, false))}
        </div>
      )}

      {cmdModalField && <ElrsCommandModal field={cmdModalField} onCancel={() => cancelElrsCommand(cmdModalField)} />}
    </div>
  );
}
