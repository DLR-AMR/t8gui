// A screenshot of the whole window for problem reports: the 3D view with everything around it (the pipeline, the
// display settings with the color range, the legend, the selection, the status bar), but without dialogs and
// notices, which lie outside `.app`. The browser draws a copy of the page as an SVG foreignObject; the copy carries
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

/** Copy the computed style and the state of form fields from \a source to its copy \a target, recursively; collect
 * the canvases, whose drawing does not come along with the copy. A property is left out where the copy gets the same
 * value anyway: from the browser's default and from its parent. That keeps the page small enough to draw quickly. */
function copyState(
  source: Element,
  target: Element,
  parent: CSSStyleDeclaration | null,
  defaults: DefaultStyles,
  canvases: [HTMLCanvasElement, HTMLElement][],
) {
  const style = getComputedStyle(source);
  const initial = defaults.of(source);
  const copy = (target as HTMLElement | SVGElement).style;
  for (let i = 0; i < style.length; i++) {
    const name = style[i];
    const value = style.getPropertyValue(name);
    if (value !== initial.get(name) || (parent && value !== parent.getPropertyValue(name))) copy.setProperty(name, value);
  }
  if (source instanceof HTMLInputElement) {
    if (source.type === 'checkbox' || source.type === 'radio') target.toggleAttribute('checked', source.checked);
    else target.setAttribute('value', source.value);
  } else if (source instanceof HTMLSelectElement) {
    [...(target as HTMLSelectElement).options].forEach((option, i) => option.toggleAttribute('selected', i === source.selectedIndex));
  } else if (source instanceof HTMLTextAreaElement) {
    target.textContent = source.value;
  } else if (source instanceof HTMLCanvasElement) {
    canvases.push([source, target as HTMLElement]);
  }
  for (let i = 0; i < source.children.length; i++) copyState(source.children[i], target.children[i], style, defaults, canvases);
}

function dataUrl(blob: Blob): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result as string);
    reader.onerror = () => reject(reader.error);
    reader.readAsDataURL(blob);
  });
}

/** The window as a PNG. \a view is the picture of the 3D view (a WebGL canvas can only be read right after it was
 * drawn); it is also the result if the window can not be drawn. */
export async function windowScreenshot(view: Blob | null): Promise<Blob | null> {
  const root = document.querySelector<HTMLElement>('.app');
  if (!root) return view;
  const defaults = new DefaultStyles();
  try {
    const copy = root.cloneNode(true) as HTMLElement;
    const canvases: [HTMLCanvasElement, HTMLElement][] = [];
    copyState(root, copy, null, defaults, canvases);
    for (const [canvas, target] of canvases) {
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
