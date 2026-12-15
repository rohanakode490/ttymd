# Markdown preview test

Resize the window while this is open: text and images should follow the width.

## Text

**Bold**, *italic*, ~~struck~~, `inline code` and [a link](https://example.com). This is one deliberately long line that should wrap to whatever width your terminal has right now, instead of stopping at a fixed column the way you described with glow.

> A block quote.
>
> > A nested one.

- Item
  - Nested item
- [x] Done task
- [ ] Open task

1. First
2. Second

Unicode: café, 日本語, → ≠ ✓ 🚀

## Images

### PNG
![PNG](images/photo.png)

### JPG
![JPG](images/photo.jpg)

### GIF
![GIF](images/photo.gif)

### WebP
![WebP](images/photo.webp)

### SVG
![SVG](images/shapes.svg)

### AVIF
![AVIF](images/photo.avif)

### TIFF
![TIFF](images/photo.tiff)

### BMP
![BMP](images/photo.bmp)

### Small image (should not be stretched)
![small](images/small.png)

### Wide image (should shrink to fit)
![wide](images/wide.png)

### HTML image tag
<img src="images/photo.png" alt="HTML img" width="200">

### Missing file (should show alt text, not crash)
![this file does not exist](images/nope.png)

## Math

Inline: the energy is $E = mc^2$, and $\alpha + \beta \le \gamma$.

Prices such as $5 and $10 should stay as plain text.

Display:

$$
x = \frac{-b \pm \sqrt{b^2 - 4ac}}{2a}
$$

$$
\sum_{i=1}^{n} i = \frac{n(n+1)}{2} \qquad \int_0^\infty e^{-x^2}\,dx = \frac{\sqrt{\pi}}{2}
$$

```math
\begin{pmatrix} a & b \\ c & d \end{pmatrix}
```

## Code

```python
def fib(n: int) -> int:
    a, b = 0, 1
    for _ in range(n):
        a, b = b, a + b
    return a  # $not math$
```

```bash
for f in images/*; do echo "$f"; done
```

```rust
fn main() {
    println!("hello");
}
```

## Table

| Format | Kind   | Animated |
|:-------|:------:|---------:|
| PNG    | raster |       no |
| GIF    | raster |      yes |
| SVG    | vector |       no |

## Diagram

```mermaid
graph LR
  A[Markdown] --> B[Parser] --> C[Terminal]
```

---

Footnote here.[^1]

[^1]: The footnote text.
