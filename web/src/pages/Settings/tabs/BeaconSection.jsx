import { Trans, useLingui } from '@lingui/react/macro';
import { useContext, useEffect, useRef, useState } from 'preact/hooks';
import { SettingsFormField } from '../../../components/SettingsFormField.jsx';
import { ApiServiceContext } from '../../../services/ApiService.js';

// Matches the firmware default (Settings.h) and the barista lights' power-on color.
const DEFAULT_COLOR = '#ff5000';

function BeaconLightFields({ idPrefix, title, formData, onChange }) {
  const { t } = useLingui();
  const colorKey = `${idPrefix}Color`;
  const brightnessKey = `${idPrefix}Brightness`;
  const color = formData[colorKey] || DEFAULT_COLOR;
  const brightness = formData[brightnessKey] ?? 255;
  const pct = ((brightness / 255) * 100).toFixed(0);
  const isDefault = color.toLowerCase() === DEFAULT_COLOR;

  return (
    <div className='space-y-3'>
      <h4 className='font-medium'>{title}</h4>
      <SettingsFormField label={t`Color`} htmlFor={colorKey} noMargin>
        <div className='flex items-center gap-2'>
          <label className='input input-bordered w-full cursor-pointer p-1' htmlFor={colorKey}>
            <div className='h-full w-full rounded-sm' style={{ backgroundColor: color }}>
              <input
                id={colorKey}
                name={colorKey}
                type='color'
                className='input cursor-pointer opacity-0'
                value={color}
                onInput={onChange(colorKey)}
              />
            </div>
          </label>
          <button
            type='button'
            className='btn btn-outline'
            disabled={isDefault}
            onClick={() => onChange(colorKey)({ currentTarget: { value: DEFAULT_COLOR } })}
          >
            <Trans>Default</Trans>
          </button>
        </div>
      </SettingsFormField>
      <SettingsFormField label={t`Brightness (${pct}%)`} htmlFor={brightnessKey} noMargin>
        <input
          id={brightnessKey}
          name={brightnessKey}
          type='range'
          className='range w-full'
          min={0}
          max={255}
          step={1}
          value={brightness}
          onInput={onChange(brightnessKey)}
        />
      </SettingsFormField>
    </div>
  );
}

// While active, mirrors the unsaved light values to the machine without storing them. The display drops a preview
// that stops being repeated, so closing the browser also reverts to the saved colors.
function useLightPreview(active, formData) {
  const apiService = useContext(ApiServiceContext);
  const latest = useRef();
  latest.current = {
    tankColor: formData.beaconTankColor || DEFAULT_COLOR,
    tankBrightness: Number(formData.beaconTankBrightness ?? 255),
    baristaColor: formData.beaconBaristaColor || DEFAULT_COLOR,
    baristaBrightness: Number(formData.beaconBaristaBrightness ?? 255),
  };

  useEffect(() => {
    if (!active) return;
    const send = message => {
      try {
        apiService.send(message);
      } catch {
        // Not connected: the display's preview simply expires.
      }
    };
    let sent = '';
    let sentAt = 0;
    const tick = () => {
      const values = JSON.stringify(latest.current);
      if (values === sent && Date.now() - sentAt < 1000) return;
      sent = values;
      sentAt = Date.now();
      send({ tp: 'req:beacon:preview', ...latest.current });
    };
    tick();
    const timer = setInterval(tick, 100);
    return () => {
      clearInterval(timer);
      send({ tp: 'req:beacon:preview:stop' });
    };
  }, [active, apiService]);
}

// Same card layout as the other plugins in PluginCard: title on the left, toggle on the right.
export function BeaconSection({ formData, onChange, saving }) {
  const { t } = useLingui();
  const [previewing, setPreviewing] = useState(false);
  const wasSaving = useRef(false);
  useLightPreview(previewing && !!formData.beaconEnabled, formData);

  // End the preview once a save has finished: the saved values are then what the display shows.
  useEffect(() => {
    if (wasSaving.current && !saving) setPreviewing(false);
    wasSaving.current = saving;
  }, [saving]);

  const onLightChange = key => {
    const apply = onChange(key);
    return e => {
      setPreviewing(true);
      apply(e);
    };
  };
  return (
    <div className='bg-base-200 rounded-lg p-4'>
      <div className='flex items-center justify-between'>
        <span className='text-xl font-medium'>
          <Trans>Barista Lights</Trans>
        </span>
        <input
          id='beaconEnabled'
          name='beaconEnabled'
          value='beaconEnabled'
          type='checkbox'
          className='toggle toggle-primary'
          checked={!!formData.beaconEnabled}
          onChange={onChange('beaconEnabled')}
          aria-label={t`Enable Barista Lights`}
        />
      </div>
      {formData.beaconEnabled && (
        <div className='border-base-300 mt-4 space-y-4 border-t pt-4'>
          <p className='text-sm opacity-70'>
            <Trans>
              Sends the machine mode, brewing state and the light settings below over Bluetooth to a
              Barista Lights accessory. The accessory only listens; it cannot control the machine.
            </Trans>
          </p>
          <div className='grid grid-cols-1 gap-6 md:grid-cols-2'>
            <BeaconLightFields
              idPrefix='beaconTank'
              title={t`Tank light`}
              formData={formData}
              onChange={onLightChange}
            />
            <BeaconLightFields
              idPrefix='beaconBarista'
              title={t`Group head lights`}
              formData={formData}
              onChange={onLightChange}
            />
          </div>
        </div>
      )}
    </div>
  );
}
