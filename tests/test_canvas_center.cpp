// SPDX-License-Identifier: GPL-3.0-or-later
// LCOS #148: Canvas Size placement (Top-left / Center).

#include "doc/commands_layers.hpp"
#include "doc/document.hpp"
#include "raster/transform.hpp"

#include <cstdio>
#include <memory>
#include <vector>

namespace {

using lundukepaint::AllLayersBufferCommand;
using lundukepaint::CanvasAnchor;
using lundukepaint::Color;
using lundukepaint::Document;
using lundukepaint::Layer;
using lundukepaint::StackXform;
using lundukepaint::StackXformKind;

int expect(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "test_canvas_center: %s\n", msg);
    return 1;
  }
  return 0;
}

const Color kFill{0, 0, 255, 255};

// Pixel color encodes its position: r = x, g = y.
Color at(int x, int y) {
  return Color{static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), 0, 255};
}

void paint_positions(Layer& layer) {
  for (int y = 0; y < layer.height(); ++y) {
    for (int x = 0; x < layer.width(); ++x) {
      layer.set_pixel(x, y, at(x, y));
    }
  }
}

std::unique_ptr<Document> make_doc(int w, int h) {
  auto doc = Document::create(w, h, Color::white(), "Background");
  paint_positions(doc->layers().active_layer());
  return doc;
}

std::vector<std::uint8_t> snapshot_all(const Document& doc) {
  std::vector<std::uint8_t> out;
  out.push_back(static_cast<std::uint8_t>(doc.width()));
  out.push_back(static_cast<std::uint8_t>(doc.height()));
  for (int i = 0; i < doc.layers().count(); ++i) {
    const Layer& layer = doc.layers().at(i);
    out.push_back(static_cast<std::uint8_t>(layer.width()));
    out.push_back(static_cast<std::uint8_t>(layer.height()));
    out.push_back(static_cast<std::uint8_t>(layer.offset_x() + 128));
    out.push_back(static_cast<std::uint8_t>(layer.offset_y() + 128));
    for (int y = 0; y < layer.height(); ++y) {
      for (int x = 0; x < layer.width(); ++x) {
        const Color c = layer.pixel(x, y);
        out.push_back(c.r);
        out.push_back(c.g);
        out.push_back(c.b);
        out.push_back(c.a);
      }
    }
  }
  return out;
}

void resize(Document& doc, int nw, int nh, CanvasAnchor anchor) {
  StackXform xform;
  xform.kind = StackXformKind::ResizeCanvas;
  xform.old_w = doc.width();
  xform.old_h = doc.height();
  xform.new_w = nw;
  xform.new_h = nh;
  xform.fill = kFill;
  xform.anchor = anchor;
  auto cmd = std::make_unique<AllLayersBufferCommand>("Canvas size", doc.snapshot_layers(),
                                                      doc.layers().active_index(), xform);
  doc.commit(std::move(cmd));
}

// Document pixel of a layer, honoring the layer offset. Outside the layer is
// treated as transparent.
Color doc_pixel(const Document& doc, int x, int y, int layer_index = 0) {
  const Layer& layer = doc.layers().at(layer_index);
  const int lx = x - layer.offset_x();
  const int ly = y - layer.offset_y();
  if (lx < 0 || ly < 0 || lx >= layer.width() || ly >= layer.height()) {
    return Color::transparent();
  }
  return layer.pixel(lx, ly);
}

// Checks that old pixel (sx, sy) now sits at (sx + dx, sy + dy) and that every
// other document pixel is the fill color.
int check_placement(const Document& doc, int old_w, int old_h, int dx, int dy, const char* what) {
  int errors = 0;
  for (int y = 0; y < doc.height(); ++y) {
    for (int x = 0; x < doc.width(); ++x) {
      const int sx = x - dx;
      const int sy = y - dy;
      const bool inside = sx >= 0 && sy >= 0 && sx < old_w && sy < old_h;
      const Color want = inside ? at(sx, sy) : kFill;
      const Color got = doc_pixel(doc, x, y);
      if (!(got == want)) {
        std::fprintf(stderr, "test_canvas_center: %s: pixel (%d,%d) is %d,%d,%d,%d\n", what, x, y,
                     got.r, got.g, got.b, got.a);
        ++errors;
        return errors;
      }
    }
  }
  return errors;
}

int check_undo_redo(Document& doc, const std::vector<std::uint8_t>& before, int nw, int nh,
                    const char* what) {
  int errors = 0;
  const std::vector<std::uint8_t> after = snapshot_all(doc);
  doc.undo();
  errors += expect(snapshot_all(doc) == before, what);
  doc.redo();
  errors += expect(doc.width() == nw && doc.height() == nh, "redo restores new size");
  errors += expect(snapshot_all(doc) == after, "redo restores resized pixels exactly");
  doc.undo();
  errors += expect(snapshot_all(doc) == before, "second undo restores original exactly");
  return errors;
}

}  // namespace

int main() {
  int errors = 0;

  errors += expect(lundukepaint::canvas_anchor_offset(4, 9, CanvasAnchor::Center) == 2,
                   "center grow offset");
  errors += expect(lundukepaint::canvas_anchor_offset(9, 4, CanvasAnchor::Center) == -2,
                   "center shrink offset truncates toward zero");
  errors += expect(lundukepaint::canvas_anchor_offset(4, 9, CanvasAnchor::TopLeft) == 0,
                   "top-left offset is zero");
  {
    StackXform xform;
    errors += expect(xform.anchor == CanvasAnchor::TopLeft, "default anchor is top-left");
  }

  // Default Top-left resize: grow and shrink keep the old behavior.
  {
    auto doc = make_doc(4, 3);
    const auto before = snapshot_all(*doc);
    resize(*doc, 7, 6, CanvasAnchor::TopLeft);
    errors += expect(doc->width() == 7 && doc->height() == 6, "top-left grow size");
    errors += check_placement(*doc, 4, 3, 0, 0, "top-left grow");
    errors += check_undo_redo(*doc, before, 7, 6, "undo top-left grow restores original exactly");
  }
  {
    auto doc = make_doc(7, 6);
    resize(*doc, 4, 3, CanvasAnchor::TopLeft);
    errors += expect(doc->width() == 4 && doc->height() == 3, "top-left shrink size");
    errors += check_placement(*doc, 7, 6, 0, 0, "top-left shrink");
  }

  // Centered grow: 4x4 -> 9x7 shifts by ((9-4)/2, (7-4)/2) = (2, 1).
  {
    auto doc = make_doc(4, 4);
    const auto before = snapshot_all(*doc);
    resize(*doc, 9, 7, CanvasAnchor::Center);
    errors += expect(doc->width() == 9 && doc->height() == 7, "centered grow size");
    errors += check_placement(*doc, 4, 4, (9 - 4) / 2, (7 - 4) / 2, "centered grow");
    errors += check_undo_redo(*doc, before, 9, 7, "undo centered grow restores original exactly");
  }

  // Centered grow with an odd difference: 4x4 -> 7x7 shifts by (1, 1).
  {
    auto doc = make_doc(4, 4);
    resize(*doc, 7, 7, CanvasAnchor::Center);
    errors += check_placement(*doc, 4, 4, 1, 1, "centered odd grow");
  }

  // Centered shrink: 9x9 -> 4x4 shifts by -2, so old pixels 2..5 survive.
  {
    auto doc = make_doc(9, 9);
    const auto before = snapshot_all(*doc);
    resize(*doc, 4, 4, CanvasAnchor::Center);
    errors += expect(doc->width() == 4 && doc->height() == 4, "centered shrink size");
    errors += check_placement(*doc, 9, 9, (4 - 9) / 2, (4 - 9) / 2, "centered shrink");
    errors += expect(doc_pixel(*doc, 0, 0) == at(2, 2), "centered shrink keeps center region");
    errors += expect(doc_pixel(*doc, 3, 3) == at(5, 5), "centered shrink keeps center corner");
    errors += check_undo_redo(*doc, before, 4, 4, "undo centered shrink restores cropped pixels");
  }

  // Centered shrink with an odd difference: 8x8 -> 5x5 shifts by -1.
  {
    auto doc = make_doc(8, 8);
    resize(*doc, 5, 5, CanvasAnchor::Center);
    errors += check_placement(*doc, 8, 8, -1, -1, "centered odd shrink");
  }

  // Mixed: wider and shorter, 6x6 -> 10x3, shift (2, -1).
  {
    auto doc = make_doc(6, 6);
    const auto before = snapshot_all(*doc);
    resize(*doc, 10, 3, CanvasAnchor::Center);
    errors += check_placement(*doc, 6, 6, 2, -1, "centered mixed resize");
    errors += check_undo_redo(*doc, before, 10, 3, "undo centered mixed resize");
  }

  // Layers that are not the full canvas move with the content when centered,
  // and stay put for the default top-left resize.
  {
    auto doc = make_doc(6, 6);
    doc->add_layer();
    Layer& upper = doc->layers().active_layer();
    const Color mark{9, 9, 9, 255};
    std::vector<std::uint8_t> patch(2 * 2 * 4, 9);
    for (std::size_t i = 3; i < patch.size(); i += 4) {
      patch[i] = 255;
    }
    upper.set_pixels(2, 2, patch.data(), 2 * 4);
    upper.set_offset(1, 2);
    const auto before = snapshot_all(*doc);
    resize(*doc, 10, 12, CanvasAnchor::Center);
    const Layer& moved = doc->layers().at(1);
    errors += expect(moved.width() == 2 && moved.height() == 2, "partial layer keeps its size");
    errors += expect(moved.offset_x() == 1 + 2 && moved.offset_y() == 2 + 3,
                     "partial layer moves by the center offset");
    errors += expect(moved.pixel(0, 0) == mark, "partial layer keeps its pixels");
    errors += check_placement(*doc, 6, 6, 2, 3, "centered grow background layer");
    doc->undo();
    errors += expect(snapshot_all(*doc) == before, "undo centered grow restores partial layer");
    doc->redo();
    errors += expect(doc->layers().at(1).offset_x() == 3 && doc->layers().at(1).offset_y() == 5,
                     "redo centered grow moves partial layer again");
  }
  {
    auto doc = make_doc(6, 6);
    doc->add_layer();
    Layer& upper = doc->layers().active_layer();
    std::vector<std::uint8_t> patch(2 * 2 * 4, 9);
    upper.set_pixels(2, 2, patch.data(), 2 * 4);
    upper.set_offset(1, 2);
    resize(*doc, 10, 12, CanvasAnchor::TopLeft);
    errors += expect(doc->layers().at(1).offset_x() == 1 && doc->layers().at(1).offset_y() == 2,
                     "top-left resize leaves partial layer offset alone");
  }

  if (errors == 0) {
    std::printf("test_canvas_center: OK\n");
  }
  return errors == 0 ? 0 : 1;
}
