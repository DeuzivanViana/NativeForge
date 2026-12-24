// What the pages share: the phone's data, this browser's theme and the event channel.
import { openSettings } from './settings.js';

export const root = document.getElementById('app');

// theme: the phone's theme (app.phoneTheme) with this browser's settings on top (settings.js).
export const app = {
  theme: null, phoneTheme: null, projects: [], templates: [], icons: [], colors: [], git: false,
  channel: null, workspace: null, device: '',
};

export const showSettings = () => openSettings(() => app.phoneTheme);
