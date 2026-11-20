// A screenshot of the window, or of a part of it: the 3D view with the legend and everything else drawn over it, and
// for the whole window also what is around it (the pipeline, the display settings with the color range, the
// selection, the status bar), but without dialogs and notices, which lie outside `.app`. The browser draws a copy of the page as an SVG foreignObject; the copy carries
// the computed style of every element, since the stylesheets do not come along, and the 3D view as an image.

/** The styles the browser gives an element without any stylesheet, by tag; measured in an empty frame. */
class DefaultStyles {
  private frame = document.createElement('iframe');
  private cache = new Map<string, Map<string, string>>();

  constructor() {
    this.frame.style.cssText = 'position: fixed; width: 0; height: 0; border: 0; visibility: hidden';
    document.body.append(this.frame);
  }

  of(element: Element): Map<string, string> {
    const key = `${element.namespaceURI} ${element.localName}`;
    let styles = this.cache.get(key);
    if (!styles) {
      const doc = this.frame.contentDocument!;
      const probe = doc.createElementNS(element.namespaceURI, element.localName);
      doc.body.append(probe);
      const style = doc.defaultView!.getComputedStyle(probe);
      styles = new Map([...style].map((name) => [name, style.getPropertyValue(name)]));
      probe.remove();
      this.cache.set(key, styles);
    }
    return styles;
  }

  dispose() {
    this.frame.remove();
  }
}

type Control = HTMLInputElement | HTMLSelectElement;

/** What the copy needs besides styles: the canvases, whose drawing does not come along, and the form controls. */
interface Replacements {
  canvases: [HTMLCanvasElement, HTMLElement][];
  controls: [Control, HTMLElement][];
}

/** Copy the computed style and the state of form fields from \a source to its copy \a target, recursively, and collect
 * what has to be replaced. A property is left out where the copy gets the same value anyway: from the browser's
 * default and from its parent. That keeps the page small enough to draw quickly. */
function copyState(source: Element, target: Element, parent: CSSStyleDeclaration | null, defaults: DefaultStyles, replace: Replacements) {
  const style = getComputedStyle(source);
  const initial = defaults.of(source);
  const copy = (target as HTMLElement | SVGElement).style;
  for (let i = 0; i < style.length; i++) {
    const name = style[i];
    const value = style.getPropertyValue(name);
    if (value !== initial.get(name) || (parent && value !== parent.getPropertyValue(name))) copy.setProperty(name, value);
  }
  if ((source instanceof HTMLInputElement && source.type !== 'hidden') || source instanceof HTMLSelectElement) {
    replace.controls.push([source, target as HTMLElement]);
  } else if (source instanceof HTMLTextAreaElement) {
    target.textContent = source.value;
  } else if (source instanceof HTMLCanvasElement) {
    replace.canvases.push([source, target as HTMLElement]);
  }
  for (let i = 0; i < source.children.length; i++) copyState(source.children[i], target.children[i], style, defaults, replace);
}

/** A plain drawing of a form control. The browser draws checkboxes, select arrows and slider tracks with its theme,
 * which a page drawn as an image does not get in every browser (they went missing), so the copy gets these instead,
 * in the page's own colors. \a target is the copy of \a control, with its computed style. */
function standIn(control: Control, target: HTMLElement): HTMLElement {
  const root = getComputedStyle(document.documentElement);
  const token = (name: string) => root.getPropertyValue(name).trim();
  const rect = control.getBoundingClientRect();
  const box = document.createElement('span');
  box.setAttribute('style', target.getAttribute('style') ?? '');
  Object.assign(box.style, {
    display: 'inline-flex',
    alignItems: 'center',
    position: 'relative',
    boxSizing: 'border-box',
    width: `${rect.width}px`,
    height: `${rect.height}px`,
    overflow: 'hidden',
    whiteSpace: 'nowrap',
  });
  const part = (style: Partial<CSSStyleDeclaration>, text = '') => {
    const element = document.createElement('span');
    Object.assign(element.style, { position: 'absolute', boxSizing: 'border-box' }, style);
    element.textContent = text;
    box.append(element);
  };
  if (control instanceof HTMLSelectElement) {
    box.append(control.selectedOptions[0]?.textContent ?? '');
    part({ right: '8px', top: '50%', transform: 'translateY(-50%)', fontSize: '0.8em' }, '\u25be');
  } else if (control.type === 'checkbox' || control.type === 'radio') {
    Object.assign(box.style, {
      justifyContent: 'center',
      border: `1px solid ${control.checked ? token('--accent') : token('--border-control')}`,
      borderRadius: control.type === 'radio' ? '50%' : '3px',
      background: control.checked ? token('--accent') : token('--panel'),
      color: token('--accent-text'),
      fontSize: `${0.8 * rect.height}px`,
      lineHeight: '1',
    });
    if (control.checked) box.textContent = '\u2713';
  } else if (control.type === 'range') {
    const min = Number(control.min || 0);
    const max = Number(control.max || 100);
    const fraction = max > min ? (Number(control.value) - min) / (max - min) : 0;
    const thumb = Math.min(14, rect.height);
    Object.assign(box.style, { border: 'none', background: 'none', padding: '0' });
    part({ left: '0', right: '0', top: '50%', height: '4px', marginTop: '-2px', borderRadius: '2px', background: token('--border-control') });
    part({ left: '0', width: `${100 * fraction}%`, top: '50%', height: '4px', marginTop: '-2px', borderRadius: '2px', background: token('--accent') });
    part({ left: `calc(${fraction} * (100% - ${thumb}px))`, top: '50%', width: `${thumb}px`, height: `${thumb}px`, marginTop: `${-thumb / 2}px`, borderRadius: '50%', background: token('--accent') });
  } else {
    box.textContent = control.value || control.placeholder;
    if (!control.value) box.style.color = token('--muted');
  }
  return box;
}

function dataUrl(blob: Blob): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result as string);
    reader.onerror = () => reject(reader.error);
    reader.readAsDataURL(blob);
  });
}

/** The element matching \a selector (the whole window by default) as a PNG. \a view is the picture of the 3D view
 * (a WebGL canvas can only be read right after it was drawn); it is also the result if the page can not be drawn. */
export async function windowScreenshot(view: Blob | null, selector = '.app'): Promise<Blob | null> {
  const root = document.querySelector<HTMLElement>(selector);
  if (!root) return view;
  const defaults = new DefaultStyles();
  try {
    const copy = root.cloneNode(true) as HTMLElement;
    const replace: Replacements = { canvases: [], controls: [] };
    copyState(root, copy, null, defaults, replace);
    for (const [control, target] of replace.controls) target.replaceWith(standIn(control, target));
    for (const [canvas, target] of replace.canvases) {
      const image = document.createElement('img');
      image.setAttribute('style', target.getAttribute('style') ?? '');
      image.src = canvas.closest('.viewport') && view ? await dataUrl(view) : canvas.toDataURL();
      target.replaceWith(image);
    }
    const width = root.clientWidth;
    const height = root.clientHeight;
    const markup = new XMLSerializer().serializeToString(copy);
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}"><foreignObject width="100%" height="100%">${markup}</foreignObject></svg>`;
    const page = new Image();
    page.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
    await page.decode();
    const scale = window.devicePixelRatio || 1;
    const canvas = document.createElement('canvas');
    canvas.width = Math.round(width * scale);
    canvas.height = Math.round(height * scale);
    const context = canvas.getContext('2d');
    if (!context) return view;
    context.scale(scale, scale);
    context.fillStyle = getComputedStyle(document.body).backgroundColor;
    context.fillRect(0, 0, width, height);
    context.drawImage(page, 0, 0, width, height);
    return await new Promise((resolve) => canvas.toBlob((blob) => resolve(blob ?? view), 'image/png'));
  } catch {
    // Browsers that refuse to draw or read back a page drawn this way still get the 3D view.
    return view;
  } finally {
    defaults.dispose();
  }
}
