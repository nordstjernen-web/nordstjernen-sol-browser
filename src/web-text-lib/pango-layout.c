/* Pango
 * pango-layout.c: High-level layout driver
 *
 * Copyright (C) 2000, 2001, 2006 Red Hat Software
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330,
 * Boston, MA 02111-1307, USA.
 */

/**
 * NsPangoLayout:
 *
 * A `NsPangoLayout` structure represents an entire paragraph of text.
 *
 * While complete access to the layout capabilities of Pango is provided
 * using the detailed interfaces for itemization and shaping, using
 * that functionality directly involves writing a fairly large amount
 * of code. `NsPangoLayout` provides a high-level driver for formatting
 * entire paragraphs of text at once. This includes paragraph-level
 * functionality such as line breaking, justification, alignment and
 * ellipsization.
 *
 * A `NsPangoLayout` is initialized with a `NsPangoContext`, UTF-8 string
 * and set of attributes for that string. Once that is done, the set of
 * formatted lines can be extracted from the object, the layout can be
 * rendered, and conversion between logical character positions within
 * the layout's text, and the physical position of the resulting glyphs
 * can be made.
 *
 * There are a number of parameters to adjust the formatting of a
 * `NsPangoLayout`. The following image shows adjustable parameters
 * (on the left) and font metrics (on the right):
 *
 * <picture>
 *   <source srcset="layout-dark.png" media="(prefers-color-scheme: dark)">
 *   <img alt="Pango Layout Parameters" src="layout-light.png">
 * </picture>
 *
 * The following images demonstrate the effect of alignment and
 * justification on the layout of text:
 *
 * | | |
 * | --- | --- |
 * | ![align=left](align-left.png) | ![align=left, justify](align-left-justify.png) |
 * | ![align=center](align-center.png) | ![align=center, justify](align-center-justify.png) |
 * | ![align=right](align-right.png) | ![align=right, justify](align-right-justify.png) |
 *
 *
 * It is possible, as well, to ignore the 2-D setup,
 * and simply treat the results of a `NsPangoLayout` as a list of lines.
 */

/**
 * NsPangoLayoutIter:
 *
 * A `NsPangoLayoutIter` can be used to iterate over the visual
 * extents of a `NsPangoLayout`.
 *
 * To obtain a `NsPangoLayoutIter`, use [method@Pango.Layout.get_iter].
 *
 * The `NsPangoLayoutIter` structure is opaque, and has no user-visible fields.
 */

#include "config.h"
#include "pango-glyph.h"                /* For ns_pango_shape() */
#include "pango-break.h"
#include "pango-item-private.h"
#include "pango-impl-utils.h"
#include "pango-glyph-item.h"
#include <string.h>
#include <math.h>
#include <locale.h>

#include <hb-ot.h>

#include "pango-layout-private.h"
#include "pango-attributes-private.h"
#include "pango-font-private.h"
#include "ns-shape-cache.h"


typedef struct _ItemProperties ItemProperties;
typedef struct _ParaBreakState ParaBreakState;
typedef struct _LastTabState LastTabState;

/* Note that letter_spacing and shape are constant across items,
 * since we pass them into itemization.
 *
 * uline and strikethrough can vary across an item, so we collect
 * all the values that we find.
 *
 * See ns_pango_layout_get_item_properties for details.
 */
struct _ItemProperties
{
  guint uline_single   : 1;
  guint uline_double   : 1;
  guint uline_low      : 1;
  guint uline_error    : 1;
  guint strikethrough  : 1;
  guint oline_single   : 1;
  guint showing_space  : 1;
  gint            letter_spacing;
  gint            word_spacing;
  gboolean        shape_set;
  NsPangoRectangle *shape_ink_rect;
  NsPangoRectangle *shape_logical_rect;
  double line_height;
  int    absolute_line_height;
  int    emphasis_room;
};

typedef struct _PangoLayoutLinePrivate NsPangoLayoutLinePrivate;

struct _PangoLayoutLinePrivate
{
  NsPangoLayoutLine line;
  guint ref_count;

  /* Extents cache status:
   *
   * LEAKED means that the user has access to this line structure or a
   * run included in this line, and so can change the glyphs/glyph-widths.
   * If this is true, extents caching will be disabled.
   */
  enum {
    NOT_CACHED,
    CACHED,
    LEAKED
  } cache_status;
  NsPangoRectangle ink_rect;
  NsPangoRectangle logical_rect;
  int height;
  int emphasis_above;
  int emphasis_below;
};

struct _PangoLayoutClass
{
  GObjectClass parent_class;


};

static gboolean
run_is_break_space (const NsPangoLayoutRun *run)
{
  return run->item->length == 0;
}

#define LINE_IS_VALID(line) ((line) && (line)->layout != NULL)

#ifdef G_DISABLE_CHECKS
#define ITER_IS_INVALID(iter) FALSE
#else
#define ITER_IS_INVALID(iter) G_UNLIKELY (check_invalid ((iter), G_STRLOC))
static gboolean
check_invalid (NsPangoLayoutIter *iter,
               const char      *loc)
{
  if (iter->line->layout == NULL)
    {
      g_warning ("%s: NsPangoLayout changed since NsPangoLayoutIter was created, iterator invalid", loc);
      return TRUE;
    }
  else
    {
      return FALSE;
    }
}
#endif

static void check_context_changed  (NsPangoLayout *layout);
static void layout_changed  (NsPangoLayout *layout);

static void ns_pango_layout_clear_lines (NsPangoLayout *layout);
static void ns_pango_layout_check_lines (NsPangoLayout *layout);

static NsPangoAttrList *ns_pango_layout_get_effective_attributes (NsPangoLayout *layout);

static NsPangoLayoutLine * ns_pango_layout_line_new         (NsPangoLayout     *layout);
static void              ns_pango_layout_line_postprocess (NsPangoLayoutLine *line,
                                                        ParaBreakState  *state,
                                                        gboolean         wrapped);

/* doesn't leak line */
static NsPangoLayoutLine * _ns_pango_layout_iter_get_line (NsPangoLayoutIter *iter);
static NsPangoLayoutRun *  _ns_pango_layout_iter_get_run  (NsPangoLayoutIter *iter);

static void ns_pango_layout_get_item_properties (NsPangoItem      *item,
                                              ItemProperties *properties);

static void ns_pango_layout_get_empty_extents_and_height_at_index (NsPangoLayout    *layout,
                                                                int             index,
                                                                NsPangoRectangle *logical_rect,
                                                                gboolean        apply_line_height,
                                                                int            *height);

static void ns_pango_layout_add_emphasis_room (NsPangoLayout *layout);

static int ns_pango_layout_line_get_width (NsPangoLayoutLine *line);

static void ns_pango_layout_finalize    (GObject          *object);

G_DEFINE_TYPE (NsPangoLayout, ns_pango_layout, G_TYPE_OBJECT)

static void
ns_pango_layout_init (NsPangoLayout *layout)
{
  layout->serial = 1;
  layout->attrs = NULL;
  layout->font_desc = NULL;
  layout->text = NULL;
  layout->length = 0;
  layout->width = -1;
  layout->height = -1;
  layout->indent = 0;
  layout->spacing = 0;
  layout->line_spacing = 0.0;

  layout->alignment = NS_PANGO_ALIGN_LEFT;
  layout->justify = FALSE;
  layout->justify_last_line = FALSE;
  layout->continues = FALSE;
  layout->auto_dir = TRUE;
  layout->single_paragraph = FALSE;

  layout->log_attrs = NULL;
  layout->lines = NULL;
  layout->line_count = 0;

  layout->tab_width = -1;
  layout->decimal = 0;
  layout->unknown_glyphs_count = -1;

  layout->wrap = NS_PANGO_WRAP_WORD;
  layout->is_wrapped = FALSE;
  layout->ellipsize = NS_PANGO_ELLIPSIZE_NONE;
  layout->is_ellipsized = FALSE;
}

static void
ns_pango_layout_class_init (NsPangoLayoutClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->finalize = ns_pango_layout_finalize;
}

static void
ns_pango_layout_finalize (GObject *object)
{
  NsPangoLayout *layout;

  layout = NS_PANGO_LAYOUT (object);

  ns_pango_layout_clear_lines (layout);
  g_free (layout->log_attrs);

  if (layout->context)
    g_object_unref (layout->context);

  if (layout->attrs)
    ns_pango_attr_list_unref (layout->attrs);

  g_free (layout->text);

  if (layout->font_desc)
    ns_pango_font_description_free (layout->font_desc);

  if (layout->tabs)
    ns_pango_tab_array_free (layout->tabs);

  G_OBJECT_CLASS (ns_pango_layout_parent_class)->finalize (object);
}

/**
 * ns_pango_layout_new:
 * @context: a `NsPangoContext`
 *
 * Create a new `NsPangoLayout` object with attributes initialized to
 * default values for a particular `NsPangoContext`.
 *
 * Returns: (transfer full): the newly allocated `NsPangoLayout`
 */
NsPangoLayout *
ns_pango_layout_new (NsPangoContext *context)
{
  NsPangoLayout *layout;

  g_return_val_if_fail (context != NULL, NULL);

  layout = g_object_new (NS_TYPE_PANGO_LAYOUT, NULL);

  layout->context = context;
  layout->context_serial = ns_pango_context_get_serial (context);
  g_object_ref (context);

  return layout;
}

/**
 * ns_pango_layout_get_context:
 * @layout: a `NsPangoLayout`
 *
 * Retrieves the `NsPangoContext` used for this layout.
 *
 * Returns: (transfer none): the `NsPangoContext` for the layout
 */
NsPangoContext *
ns_pango_layout_get_context (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, NULL);

  return layout->context;
}

/**
 * ns_pango_layout_set_width:
 * @layout: a `NsPangoLayout`.
 * @width: the desired width in Pango units, or -1 to indicate that no
 *   wrapping or ellipsization should be performed.
 *
 * Sets the width to which the lines of the `NsPangoLayout` should wrap or
 * get ellipsized.
 *
 * The default value is -1: no width set.
 */
void
ns_pango_layout_set_width (NsPangoLayout *layout,
                        int          width)
{
  g_return_if_fail (layout != NULL);

  if (width < 0)
    width = -1;

  if (width != layout->width)
    {
      layout->width = width;
      layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_width:
 * @layout: a `NsPangoLayout`
 *
 * Gets the width to which the lines of the `NsPangoLayout` should wrap.
 *
 * Returns: the width in Pango units, or -1 if no width set.
 */
int
ns_pango_layout_get_width (NsPangoLayout    *layout)
{
  g_return_val_if_fail (layout != NULL, 0);
  return layout->width;
}

/**
 * ns_pango_layout_set_height:
 * @layout: a `NsPangoLayout`.
 * @height: the desired height of the layout in Pango units if positive,
 *   or desired number of lines if negative.
 *
 * Sets the height to which the `NsPangoLayout` should be ellipsized at.
 *
 * There are two different behaviors, based on whether @height is positive
 * or negative.
 *
 * If @height is positive, it will be the maximum height of the layout. Only
 * lines would be shown that would fit, and if there is any text omitted,
 * an ellipsis added. At least one line is included in each paragraph regardless
 * of how small the height value is. A value of zero will render exactly one
 * line for the entire layout.
 *
 * If @height is negative, it will be the (negative of) maximum number of lines
 * per paragraph. That is, the total number of lines shown may well be more than
 * this value if the layout contains multiple paragraphs of text.
 * The default value of -1 means that the first line of each paragraph is ellipsized.
 * This behavior may be changed in the future to act per layout instead of per
 * paragraph. File a bug against pango at
 * [https://gitlab.gnome.org/gnome/pango](https://gitlab.gnome.org/gnome/pango)
 * if your code relies on this behavior.
 *
 * Height setting only has effect if a positive width is set on
 * @layout and ellipsization mode of @layout is not %NS_PANGO_ELLIPSIZE_NONE.
 * The behavior is undefined if a height other than -1 is set and
 * ellipsization mode is set to %NS_PANGO_ELLIPSIZE_NONE, and may change in the
 * future.
 *
 * Since: 1.20
 */
void
ns_pango_layout_set_height (NsPangoLayout *layout,
                         int          height)
{
  g_return_if_fail (layout != NULL);

  if (height != layout->height)
    {
      layout->height = height;

      /* Do not invalidate if the number of lines requested is
       * larger than the total number of lines in layout.
       * Bug 549003
       */
      if (layout->ellipsize != NS_PANGO_ELLIPSIZE_NONE &&
          !(layout->lines && layout->is_ellipsized == FALSE &&
            height < 0 && layout->line_count <= (guint) -height))
        layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_height:
 * @layout: a `NsPangoLayout`
 *
 * Gets the height of layout used for ellipsization.
 *
 * See [method@Pango.Layout.set_height] for details.
 *
 * Returns: the height, in Pango units if positive,
 *   or number of lines if negative.
 *
 * Since: 1.20
 */
int
ns_pango_layout_get_height (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, 0);
  return layout->height;
}

/**
 * ns_pango_layout_set_wrap:
 * @layout: a `NsPangoLayout`
 * @wrap: the wrap mode
 *
 * Sets the wrap mode.
 *
 * The wrap mode only has effect if a width is set on the layout
 * with [method@Pango.Layout.set_width]. To turn off wrapping,
 * set the width to -1.
 *
 * The default value is %NS_PANGO_WRAP_WORD.
 */
void
ns_pango_layout_set_wrap (NsPangoLayout   *layout,
                       NsPangoWrapMode  wrap)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  if (layout->wrap != wrap)
    {
      layout->wrap = wrap;

      if (layout->width != -1)
        layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_wrap:
 * @layout: a `NsPangoLayout`
 *
 * Gets the wrap mode for the layout.
 *
 * Use [method@Pango.Layout.is_wrapped] to query whether
 * any paragraphs were actually wrapped.
 *
 * Returns: active wrap mode.
 */
NsPangoWrapMode
ns_pango_layout_get_wrap (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), 0);

  return layout->wrap;
}

/**
 * ns_pango_layout_set_indent:
 * @layout: a `NsPangoLayout`
 * @indent: the amount by which to indent
 *
 * Sets the width in Pango units to indent each paragraph.
 *
 * A negative value of @indent will produce a hanging indentation.
 * That is, the first line will have the full width, and subsequent
 * lines will be indented by the absolute value of @indent.
 *
 * The indent setting is ignored if layout alignment is set to
 * %NS_PANGO_ALIGN_CENTER.
 *
 * The default value is 0.
 */
void
ns_pango_layout_set_indent (NsPangoLayout *layout,
                         int          indent)
{
  g_return_if_fail (layout != NULL);

  if (indent != layout->indent)
    {
      layout->indent = indent;
      layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_indent:
 * @layout: a `NsPangoLayout`
 *
 * Gets the paragraph indent width in Pango units.
 *
 * A negative value indicates a hanging indentation.
 *
 * Returns: the indent in Pango units
 */
int
ns_pango_layout_get_indent (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, 0);
  return layout->indent;
}

void
ns_pango_layout_set_strut_line_height (NsPangoLayout *layout,
                                       int            line_height)
{
  g_return_if_fail (layout != NULL);

  line_height = MAX (line_height, 0);
  if (line_height != layout->strut_line_height)
    {
      layout->strut_line_height = line_height;
      layout_changed (layout);
    }
}

int
ns_pango_layout_get_strut_line_height (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, 0);
  return layout->strut_line_height;
}

void
ns_pango_layout_set_emphasis_space (NsPangoLayout *layout,
                                    int            above,
                                    int            below)
{
  g_return_if_fail (layout != NULL);

  above = MAX (above, 0);
  below = MAX (below, 0);
  if (above != layout->emphasis_space_above || below != layout->emphasis_space_below)
    {
      layout->emphasis_space_above = above;
      layout->emphasis_space_below = below;
      layout_changed (layout);
    }
}

void
ns_pango_layout_set_continues (NsPangoLayout *layout,
                               gboolean       continues)
{
  g_return_if_fail (layout != NULL);

  continues = continues != FALSE;
  if (continues != layout->continues)
    {
      layout->continues = continues;
      layout_changed (layout);
    }
}

void
ns_pango_layout_get_emphasis_space (NsPangoLayout *layout,
                                    int           *above,
                                    int           *below)
{
  *above = layout->emphasis_space_above;
  *below = layout->emphasis_space_below;
}

gboolean
ns_pango_layout_get_continues (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, FALSE);
  return layout->continues;
}

/**
 * ns_pango_layout_get_spacing:
 * @layout: a `NsPangoLayout`
 *
 * Gets the amount of spacing between the lines of the layout.
 *
 * Returns: the spacing in Pango units
 */
int
ns_pango_layout_get_spacing (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, 0);
  return layout->spacing;
}

/**
 * ns_pango_layout_get_line_spacing:
 * @layout: a `NsPangoLayout`
 *
 * Gets the line spacing factor of @layout.
 *
 * See [method@Pango.Layout.set_line_spacing].
 *
 * Since: 1.44
 */
float
ns_pango_layout_get_line_spacing (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, 1.0);
  return layout->line_spacing;
}

/**
 * ns_pango_layout_set_attributes:
 * @layout: a `NsPangoLayout`
 * @attrs: (nullable) (transfer none): a `NsPangoAttrList`
 *
 * Sets the text attributes for a layout object.
 *
 * References @attrs, so the caller can unref its reference.
 */
void
ns_pango_layout_set_attributes (NsPangoLayout   *layout,
                             NsPangoAttrList *attrs)
{
  NsPangoAttrList *old_attrs;

  g_return_if_fail (layout != NULL);

  /* Both empty */
  if (!attrs && !layout->attrs)
    return;

  if (layout->attrs &&
      ns_pango_attr_list_equal (layout->attrs, attrs))
    return;

  old_attrs = layout->attrs;

  /* We always clear lines such that this function can be called
   * whenever attrs changes.
   */
  layout->attrs = attrs;
  if (layout->attrs)
    ns_pango_attr_list_ref (layout->attrs);

  g_clear_pointer (&layout->log_attrs, g_free);
  layout_changed (layout);

  if (old_attrs)
    ns_pango_attr_list_unref (old_attrs);
  layout->tab_width = -1;
}

/**
 * ns_pango_layout_get_attributes:
 * @layout: a `NsPangoLayout`
 *
 * Gets the attribute list for the layout, if any.
 *
 * Returns: (transfer none) (nullable): a `NsPangoAttrList`
 */
NsPangoAttrList*
ns_pango_layout_get_attributes (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NULL);

  return layout->attrs;
}

/**
 * ns_pango_layout_set_font_description:
 * @layout: a `NsPangoLayout`
 * @desc: (nullable): the new `NsPangoFontDescription`
 *   to unset the current font description
 *
 * Sets the default font description for the layout.
 *
 * If no font description is set on the layout, the
 * font description from the layout's context is used.
 */
void
ns_pango_layout_set_font_description (NsPangoLayout                *layout,
                                   const NsPangoFontDescription *desc)
{
  g_return_if_fail (layout != NULL);

  if (desc != layout->font_desc &&
      (!desc || !layout->font_desc || !ns_pango_font_description_equal(desc, layout->font_desc)))
    {
      if (layout->font_desc)
        ns_pango_font_description_free (layout->font_desc);

      layout->font_desc = desc ? ns_pango_font_description_copy (desc) : NULL;

      layout_changed (layout);
      layout->tab_width = -1;
    }
}

/**
 * ns_pango_layout_get_font_description:
 * @layout: a `NsPangoLayout`
 *
 * Gets the font description for the layout, if any.
 *
 * Returns: (transfer none) (nullable): a pointer to the
 *   layout's font description, or %NULL if the font description
 *   from the layout's context is inherited.
 *
 * Since: 1.8
 */
const NsPangoFontDescription *
ns_pango_layout_get_font_description (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NULL);

  return layout->font_desc;
}

/**
 * ns_pango_layout_set_justify:
 * @layout: a `NsPangoLayout`
 * @justify: whether the lines in the layout should be justified
 *
 * Sets whether each complete line should be stretched to fill the
 * entire width of the layout.
 *
 * Stretching is typically done by adding whitespace, but for some scripts
 * (such as Arabic), the justification may be done in more complex ways,
 * like extending the characters.
 *
 * Note that this setting is not implemented and so is ignored in
 * Pango older than 1.18.
 *
 * Note that tabs and justification conflict with each other:
 * Justification will move content away from its tab-aligned
 * positions.
 *
 * The default value is %FALSE.
 *
 * Also see [method@Pango.Layout.set_justify_last_line].
 */
void
ns_pango_layout_set_justify (NsPangoLayout *layout,
                          gboolean     justify)
{
  g_return_if_fail (layout != NULL);

  if (justify != layout->justify)
    {
      layout->justify = justify;

      if (layout->is_ellipsized ||
          layout->is_wrapped ||
          layout->justify_last_line)
        layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_justify:
 * @layout: a `NsPangoLayout`
 *
 * Gets whether each complete line should be stretched to fill the entire
 * width of the layout.
 *
 * Returns: the justify value
 */
gboolean
ns_pango_layout_get_justify (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, FALSE);
  return layout->justify;
}

/**
 * ns_pango_layout_set_justify_last_line:
 * @layout: a `NsPangoLayout`
 * @justify: whether the last line in the layout should be justified
 *
 * Sets whether the last line should be stretched to fill the
 * entire width of the layout.
 *
 * This only has an effect if [method@Pango.Layout.set_justify] has
 * been called as well.
 *
 * The default value is %FALSE.
 *
 * Since: 1.50
 */
void
ns_pango_layout_set_justify_last_line (NsPangoLayout *layout,
                                    gboolean     justify)
{
  g_return_if_fail (layout != NULL);

  if (justify != layout->justify_last_line)
    {
      layout->justify_last_line = justify;

      if (layout->justify)
        layout_changed (layout);
    }
}

/**
 * ns_pango_layout_set_auto_dir:
 * @layout: a `NsPangoLayout`
 * @auto_dir: if %TRUE, compute the bidirectional base direction
 *   from the layout's contents
 *
 * Sets whether to calculate the base direction
 * for the layout according to its contents.
 *
 * When this flag is on (the default), then paragraphs in @layout that
 * begin with strong right-to-left characters (Arabic and Hebrew principally),
 * will have right-to-left layout, paragraphs with letters from other scripts
 * will have left-to-right layout. Paragraphs with only neutral characters
 * get their direction from the surrounding paragraphs.
 *
 * When %FALSE, the choice between left-to-right and right-to-left
 * layout is done according to the base direction of the layout's
 * `NsPangoContext`. (See [method@Pango.Context.set_base_dir]).
 *
 * When the auto-computed direction of a paragraph differs from the
 * base direction of the context, the interpretation of
 * %NS_PANGO_ALIGN_LEFT and %NS_PANGO_ALIGN_RIGHT are swapped.
 *
 * Since: 1.4
 */
void
ns_pango_layout_set_auto_dir (NsPangoLayout *layout,
                           gboolean     auto_dir)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  auto_dir = auto_dir != FALSE;

  if (auto_dir != layout->auto_dir)
    {
      layout->auto_dir = auto_dir;
      layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_auto_dir:
 * @layout: a `NsPangoLayout`
 *
 * Gets whether to calculate the base direction for the layout
 * according to its contents.
 *
 * See [method@Pango.Layout.set_auto_dir].
 *
 * Returns: %TRUE if the bidirectional base direction
 *   is computed from the layout's contents, %FALSE otherwise
 *
 * Since: 1.4
 */
gboolean
ns_pango_layout_get_auto_dir (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), TRUE);

  return layout->auto_dir;
}

/**
 * ns_pango_layout_set_alignment:
 * @layout: a `NsPangoLayout`
 * @alignment: the alignment
 *
 * Sets the alignment for the layout: how partial lines are
 * positioned within the horizontal space available.
 *
 * The default alignment is %NS_PANGO_ALIGN_LEFT.
 */
void
ns_pango_layout_set_alignment (NsPangoLayout   *layout,
                            NsPangoAlignment alignment)
{
  g_return_if_fail (layout != NULL);

  if (alignment != layout->alignment)
    {
      layout->alignment = alignment;
      layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_alignment:
 * @layout: a `NsPangoLayout`
 *
 * Gets the alignment for the layout: how partial lines are
 * positioned within the horizontal space available.
 *
 * Returns: the alignment
 */
NsPangoAlignment
ns_pango_layout_get_alignment (NsPangoLayout *layout)
{
  g_return_val_if_fail (layout != NULL, NS_PANGO_ALIGN_LEFT);
  return layout->alignment;
}


/**
 * ns_pango_layout_set_tabs:
 * @layout: a `NsPangoLayout`
 * @tabs: (nullable): a `NsPangoTabArray`
 *
 * Sets the tabs to use for @layout, overriding the default tabs.
 *
 * `NsPangoLayout` will place content at the next tab position
 * whenever it meets a Tab character (U+0009).
 *
 * By default, tabs are every 8 spaces. If @tabs is %NULL, the
 * default tabs are reinstated. @tabs is copied into the layout;
 * you must free your copy of @tabs yourself.
 *
 * Note that tabs and justification conflict with each other:
 * Justification will move content away from its tab-aligned
 * positions. The same is true for alignments other than
 * %NS_PANGO_ALIGN_LEFT.
 */
void
ns_pango_layout_set_tabs (NsPangoLayout   *layout,
                       NsPangoTabArray *tabs)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));


  if (tabs != layout->tabs)
    {
      g_clear_pointer (&layout->tabs, ns_pango_tab_array_free);

      if (tabs)
        {
          layout->tabs = ns_pango_tab_array_copy (tabs);
          ns_pango_tab_array_sort (layout->tabs);
        }

      layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_tabs:
 * @layout: a `NsPangoLayout`
 *
 * Gets the current `NsPangoTabArray` used by this layout.
 *
 * If no `NsPangoTabArray` has been set, then the default tabs are
 * in use and %NULL is returned. Default tabs are every 8 spaces.
 *
 * The return value should be freed with [method@Pango.TabArray.free].
 *
 * Returns: (transfer full) (nullable): a copy of the tabs for this layout
 */
NsPangoTabArray*
ns_pango_layout_get_tabs (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NULL);

  if (layout->tabs)
    return ns_pango_tab_array_copy (layout->tabs);
  else
    return NULL;
}

/**
 * ns_pango_layout_get_single_paragraph_mode:
 * @layout: a `NsPangoLayout`
 *
 * Obtains whether @layout is in single paragraph mode.
 *
 * See [method@Pango.Layout.set_single_paragraph_mode].
 *
 * Returns: %TRUE if the layout does not break paragraphs
 *   at paragraph separator characters, %FALSE otherwise
 */
gboolean
ns_pango_layout_get_single_paragraph_mode (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), FALSE);

  return layout->single_paragraph;
}

/**
 * ns_pango_layout_set_ellipsize:
 * @layout: a `NsPangoLayout`
 * @ellipsize: the new ellipsization mode for @layout
 *
 * Sets the type of ellipsization being performed for @layout.
 *
 * Depending on the ellipsization mode @ellipsize text is
 * removed from the start, middle, or end of text so they
 * fit within the width and height of layout set with
 * [method@Pango.Layout.set_width] and [method@Pango.Layout.set_height].
 *
 * If the layout contains characters such as newlines that
 * force it to be layed out in multiple paragraphs, then whether
 * each paragraph is ellipsized separately or the entire layout
 * is ellipsized as a whole depends on the set height of the layout.
 *
 * The default value is %NS_PANGO_ELLIPSIZE_NONE.
 *
 * See [method@Pango.Layout.set_height] for details.
 *
 * Since: 1.6
 */
void
ns_pango_layout_set_ellipsize (NsPangoLayout        *layout,
                            NsPangoEllipsizeMode  ellipsize)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  if (ellipsize != layout->ellipsize)
    {
      layout->ellipsize = ellipsize;

      if (layout->is_ellipsized || layout->is_wrapped)
        layout_changed (layout);
    }
}

/**
 * ns_pango_layout_get_ellipsize:
 * @layout: a `NsPangoLayout`
 *
 * Gets the type of ellipsization being performed for @layout.
 *
 * See [method@Pango.Layout.set_ellipsize].
 *
 * Use [method@Pango.Layout.is_ellipsized] to query whether any
 * paragraphs were actually ellipsized.
 *
 * Returns: the current ellipsization mode for @layout
 *
 * Since: 1.6
 */
NsPangoEllipsizeMode
ns_pango_layout_get_ellipsize (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NS_PANGO_ELLIPSIZE_NONE);

  return layout->ellipsize;
}

gboolean
ns_pango_layout_is_ellipsized (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), FALSE);

  ns_pango_layout_check_lines (layout);
  return layout->is_ellipsized;
}

/**
 * ns_pango_layout_set_text:
 * @layout: a `NsPangoLayout`
 * @text: the text
 * @length: maximum length of @text, in bytes. -1 indicates that
 *   the string is nul-terminated and the length should be calculated.
 *   The text will also be truncated on encountering a nul-termination
 *   even when @length is positive.
 *
 * Sets the text of the layout.
 *
 * This function validates @text and renders invalid UTF-8
 * with a placeholder glyph.
 *
 * Note that if you have used [method@Pango.Layout.set_markup] or
 * [method@Pango.Layout.set_markup_with_accel] on @layout before, you
 * may want to call [method@Pango.Layout.set_attributes] to clear the
 * attributes set on the layout from the markup as this function does
 * not clear attributes.
 */
void
ns_pango_layout_set_text (NsPangoLayout *layout,
                       const char  *text,
                       int          length)
{
  char *old_text, *start, *end;

  g_return_if_fail (layout != NULL);
  g_return_if_fail (length == 0 || text != NULL);

  old_text = layout->text;

  if (length < 0)
    {
      layout->length = strlen (text);
      layout->text = g_strndup (text, layout->length);
    }
  else if (length > 0)
    {
      /* This is not exactly what we want.  We don't need the padding...
       */
      layout->length = length;
      layout->text = g_strndup (text, length);
    }
  else
    {
      layout->length = 0;
      layout->text = g_malloc0 (1);
    }

  /* validate it, and replace invalid bytes with -1 */
  start = layout->text;
  for (;;) {
    gboolean valid;

    valid = g_utf8_validate (start, -1, (const char **)&end);

    if (!*end)
      break;

    /* Replace invalid bytes with -1.  The -1 will be converted to
     * ((gunichar) -1) by glib, and that in turn yields a glyph value of
     * ((NsPangoGlyph) -1) by NS_PANGO_GET_UNKNOWN_GLYPH(-1),
     * and that's NS_PANGO_GLYPH_INVALID_INPUT.
     */
    if (!valid)
      *end++ = -1;

    start = end;
  }

  if (start != layout->text)
    /* TODO: Write out the beginning excerpt of text? */
    g_warning ("Invalid UTF-8 string passed to ns_pango_layout_set_text()");

  layout->n_chars = ns_pango_utf8_strlen (layout->text, -1);
  layout->length = strlen (layout->text);

  g_clear_pointer (&layout->log_attrs, g_free);
  layout_changed (layout);

  g_free (old_text);
}

/**
 * ns_pango_layout_get_text:
 * @layout: a `NsPangoLayout`
 *
 * Gets the text in the layout.
 *
 * The returned text should not be freed or modified.
 *
 * Returns: (transfer none): the text in the @layout
 */
const char*
ns_pango_layout_get_text (NsPangoLayout *layout)
{
  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NULL);

  /* We don't ever want to return NULL as the text.
   */
  if (G_UNLIKELY (!layout->text))
    return "";

  return layout->text;
}

static void
check_context_changed (NsPangoLayout *layout)
{
  guint old_serial = layout->context_serial;

  layout->context_serial = ns_pango_context_get_serial (layout->context);

  if (old_serial != layout->context_serial)
    ns_pango_layout_context_changed (layout);
}

static void
layout_changed (NsPangoLayout *layout)
{
  layout->serial++;
  if (layout->serial == 0)
    layout->serial++;

  ns_pango_layout_clear_lines (layout);
}

/**
 * ns_pango_layout_context_changed:
 * @layout: a `NsPangoLayout`
 *
 * Forces recomputation of any state in the `NsPangoLayout` that
 * might depend on the layout's context.
 *
 * This function should be called if you make changes to the context
 * subsequent to creating the layout.
 */
void
ns_pango_layout_context_changed (NsPangoLayout *layout)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  layout_changed (layout);
  layout->tab_width = -1;
}

/**
 * ns_pango_layout_get_log_attrs_readonly:
 * @layout: a `NsPangoLayout`
 * @n_attrs: (out): location to store the number of the attributes in
 *   the array
 *
 * Retrieves an array of logical attributes for each character in
 * the @layout.
 *
 * This is a faster alternative to [method@Pango.Layout.get_log_attrs].
 * The returned array is part of @layout and must not be modified.
 * Modifying the layout will invalidate the returned array.
 *
 * The number of attributes returned in @n_attrs will be one more
 * than the total number of characters in the layout, since there
 * need to be attributes corresponding to both the position before
 * the first character and the position after the last character.
 *
 * Returns: (array length=n_attrs): an array of logical attributes
 *
 * Since: 1.30
 */
const NsPangoLogAttr *
ns_pango_layout_get_log_attrs_readonly (NsPangoLayout *layout,
                                     gint        *n_attrs)
{
  if (n_attrs)
    *n_attrs = 0;
  g_return_val_if_fail (layout != NULL, NULL);

  ns_pango_layout_check_lines (layout);

  if (n_attrs)
    *n_attrs = layout->n_chars + 1;

  return layout->log_attrs;
}


/**
 * ns_pango_layout_get_line_count:
 * @layout: `NsPangoLayout`
 *
 * Retrieves the count of lines for the @layout.
 *
 * Returns: the line count
 */
int
ns_pango_layout_get_line_count (NsPangoLayout   *layout)
{
  g_return_val_if_fail (layout != NULL, 0);

  ns_pango_layout_check_lines (layout);
  return layout->line_count;
}

/**
 * ns_pango_layout_get_lines_readonly:
 * @layout: a `NsPangoLayout`
 *
 * Returns the lines of the @layout as a list.
 *
 * This is a faster alternative to [method@Pango.Layout.get_lines],
 * but the user is not expected to modify the contents of the lines
 * (glyphs, glyph widths, etc.).
 *
 * Returns: (element-type Pango.LayoutLine) (transfer none): a `GSList`
 *   containing the lines in the layout. This points to internal data of the
 *   `NsPangoLayout` and must be used with care. It will become invalid on any
 *   change to the layout's text or properties. No changes should be made to
 *   the lines.
 *
 * Since: 1.16
 */
GSList *
ns_pango_layout_get_lines_readonly (NsPangoLayout *layout)
{
  ns_pango_layout_check_lines (layout);

  return layout->lines;
}

/**
 * ns_pango_layout_get_line_readonly:
 * @layout: a `NsPangoLayout`
 * @line: the index of a line, which must be between 0 and
 *   `ns_pango_layout_get_line_count(layout) - 1`, inclusive.
 *
 * Retrieves a particular line from a `NsPangoLayout`.
 *
 * This is a faster alternative to [method@Pango.Layout.get_line],
 * but the user is not expected to modify the contents of the line
 * (glyphs, glyph widths, etc.).
 *
 * Returns: (transfer none) (nullable): the requested `NsPangoLayoutLine`,
 *   or %NULL if the index is out of range. This layout line can be ref'ed
 *   and retained, but will become invalid if changes are made to the
 *   `NsPangoLayout`. No changes should be made to the line.
 *
 * Since: 1.16
 */
NsPangoLayoutLine *
ns_pango_layout_get_line_readonly (NsPangoLayout *layout,
                                int          line)
{
  GSList *list_item;
  g_return_val_if_fail (layout != NULL, NULL);

  if (line < 0)
    return NULL;

  ns_pango_layout_check_lines (layout);

  list_item = g_slist_nth (layout->lines, line);

  if (list_item)
    {
      NsPangoLayoutLine *line = list_item->data;
      return line;
    }

  return NULL;
}

/**
 * ns_pango_layout_line_index_to_x:
 * @line: a `NsPangoLayoutLine`
 * @index_: byte offset of a grapheme within the layout
 * @trailing: an integer indicating the edge of the grapheme to retrieve
 *   the position of. If > 0, the trailing edge of the grapheme,
 *   if 0, the leading of the grapheme
 * @x_pos: (out): location to store the x_offset (in Pango units)
 *
 * Converts an index within a line to a X position.
 */
void
ns_pango_layout_line_index_to_x (NsPangoLayoutLine *line,
                              int              index,
                              int              trailing,
                              int             *x_pos)
{
  NsPangoLayout *layout = line->layout;
  GSList *run_list = line->runs;
  int width = 0;

  while (run_list)
    {
      NsPangoLayoutRun *run = run_list->data;

      if (run->item->offset <= index && run->item->offset + run->item->length > index)
        {
          int offset, attr_offset;

          /* Note: we simply assert here, since our items are all internally
           * created. If that ever changes, we need to add a fallback here.
           */
          g_assert (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_HAS_CHAR_OFFSET);
          attr_offset = ((NsPangoItemPrivate *)run->item)->char_offset;
          offset = attr_offset + g_utf8_pointer_to_offset (layout->text + run->item->offset,
                                                           layout->text + index);

          if (trailing)
            {
              while (index < line->start_index + line->length &&
                     offset + 1 < layout->n_chars &&
                     !layout->log_attrs[offset + 1].is_cursor_position)
                {
                  offset++;
                  index = g_utf8_next_char (layout->text + index) - layout->text;
                }
            }
          else
            {
              while (index > line->start_index &&
                     !layout->log_attrs[offset].is_cursor_position)
                {
                  offset--;
                  index = g_utf8_prev_char (layout->text + index) - layout->text;
                }
            }

          ns_pango_glyph_string_index_to_x_full (run->glyphs,
                                              layout->text + run->item->offset,
                                              run->item->length,
                                              &run->item->analysis,
                                              layout->log_attrs + attr_offset,
                                              index - run->item->offset, trailing, x_pos);
          if (x_pos)
            *x_pos += width;

          return;
        }

      if (run_list->next || !run_is_break_space (run))
        width += ns_pango_glyph_string_get_width (run->glyphs);

      run_list = run_list->next;
    }

  if (x_pos)
    *x_pos = width;
}

static NsPangoLayoutLine *
ns_pango_layout_index_to_line (NsPangoLayout      *layout,
                            int               index,
                            int              *line_nr,
                            NsPangoLayoutLine **line_before,
                            NsPangoLayoutLine **line_after)
{
  GSList *tmp_list;
  GSList *line_list;
  NsPangoLayoutLine *line = NULL;
  NsPangoLayoutLine *prev_line = NULL;
  int i = -1;

  line_list = tmp_list = layout->lines;
  if (!line_before && layout->position_iter &&
      layout->position_iter->line->start_index <= index)
    {
      line_list = tmp_list = layout->position_iter->line_list_link;
      i = layout->position_iter->line_index - 1;
    }
  while (tmp_list)
    {
      NsPangoLayoutLine *tmp_line = tmp_list->data;

      if (tmp_line->start_index > index)
        break; /* index was in paragraph delimiters */

      prev_line = line;
      line = tmp_line;
      line_list = tmp_list;
      i++;

      if (line->start_index + line->length > index)
        break;

      tmp_list = tmp_list->next;
    }

  if (line_nr)
    *line_nr = i;

  if (line_before)
    *line_before = prev_line;

  if (line_after)
    *line_after = (line_list && line_list->next) ? line_list->next->data : NULL;

  return line;
}

/**
 * ns_pango_layout_index_to_line_x:
 * @layout: a `NsPangoLayout`
 * @index_: the byte index of a grapheme within the layout
 * @trailing: an integer indicating the edge of the grapheme to retrieve the
 *   position of. If > 0, the trailing edge of the grapheme, if 0,
 *   the leading of the grapheme
 * @line: (out) (optional): location to store resulting line index. (which will
 *   between 0 and ns_pango_layout_get_line_count(layout) - 1)
 * @x_pos: (out) (optional): location to store resulting position within line
 *   (%NS_PANGO_SCALE units per device unit)
 *
 * Converts from byte @index_ within the @layout to line and X position.
 *
 * The X position is measured from the left edge of the line.
 */
void
ns_pango_layout_index_to_line_x (NsPangoLayout *layout,
                              int          index,
                              gboolean     trailing,
                              int         *line,
                              int         *x_pos)
{
  int line_num;
  NsPangoLayoutLine *layout_line = NULL;

  g_return_if_fail (layout != NULL);
  g_return_if_fail (index >= 0);
  g_return_if_fail (index <= layout->length);

  ns_pango_layout_check_lines (layout);

  layout_line = ns_pango_layout_index_to_line (layout, index,
                                            &line_num, NULL, NULL);

  if (layout_line)
    {
      /* use end of line if index was in the paragraph delimiters */
      if (index > layout_line->start_index + layout_line->length)
        index = layout_line->start_index + layout_line->length;

      if (line)
        *line = line_num;

      ns_pango_layout_line_index_to_x (layout_line, index, trailing, x_pos);
    }
  else
    {
      if (line)
        *line = -1;
      if (x_pos)
        *x_pos = -1;
    }
}

typedef struct {
  int x;
  int pos;
} CursorPos;

/**
 * ns_pango_layout_xy_to_index:
 * @layout: a `NsPangoLayout`
 * @x: the X offset (in Pango units) from the left edge of the layout
 * @y: the Y offset (in Pango units) from the top edge of the layout
 * @index_: (out): location to store calculated byte index
 * @trailing: (out): location to store a integer indicating where
 *   in the grapheme the user clicked. It will either be zero, or the
 *   number of characters in the grapheme. 0 represents the leading edge
 *   of the grapheme.
 *
 * Converts from X and Y position within a layout to the byte index to the
 * character at that logical position.
 *
 * If the Y position is not inside the layout, the closest position is
 * chosen (the position will be clamped inside the layout). If the X position
 * is not within the layout, then the start or the end of the line is
 * chosen as described for [method@Pango.LayoutLine.x_to_index]. If either
 * the X or Y positions were not inside the layout, then the function returns
 * %FALSE; on an exact hit, it returns %TRUE.
 *
 * Returns: %TRUE if the coordinates were inside text, %FALSE otherwise
 */
gboolean
ns_pango_layout_xy_to_index (NsPangoLayout *layout,
                          int          x,
                          int          y,
                          int         *index,
                          gint        *trailing)
{
  NsPangoLayoutIter iter;
  NsPangoLayoutLine *prev_line = NULL;
  NsPangoLayoutLine *found = NULL;
  int found_line_x = 0;
  int prev_last = 0;
  int prev_line_x = 0;
  gboolean retval = FALSE;
  gboolean outside = FALSE;

  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), FALSE);

  _ns_pango_layout_get_iter (layout, &iter);

  do
    {
      NsPangoRectangle line_logical;
      int first_y, last_y;

      g_assert (!ITER_IS_INVALID (&iter));

      ns_pango_layout_iter_get_line_extents (&iter, NULL, &line_logical);
      ns_pango_layout_iter_get_line_yrange (&iter, &first_y, &last_y);

      if (y < first_y)
        {
          if (prev_line && y < (prev_last + (first_y - prev_last) / 2))
            {
              found = prev_line;
              found_line_x = prev_line_x;
            }
          else
            {
              if (prev_line == NULL)
                outside = TRUE; /* off the top */

              found = _ns_pango_layout_iter_get_line (&iter);
              found_line_x = x - line_logical.x;
            }
        }
      else if (y >= first_y &&
               y < last_y)
        {
          found = _ns_pango_layout_iter_get_line (&iter);
          found_line_x = x - line_logical.x;
        }

      prev_line = _ns_pango_layout_iter_get_line (&iter);
      prev_last = last_y;
      prev_line_x = x - line_logical.x;

      if (found != NULL)
        break;
    }
  while (ns_pango_layout_iter_next_line (&iter));

  _ns_pango_layout_iter_destroy (&iter);

  if (found == NULL)
    {
      /* Off the bottom of the layout */
      outside = TRUE;

      found = prev_line;
      found_line_x = prev_line_x;
    }

  retval = ns_pango_layout_line_x_to_index (found,
                                         found_line_x,
                                         index, trailing);

  if (outside)
    retval = FALSE;

  return retval;
}

static void layout_iter_init       (NsPangoLayoutIter *iter,
                                    NsPangoLayout     *layout);
static void layout_iter_start_line (NsPangoLayoutIter *iter,
                                    GSList            *link,
                                    int                line_index);

static NsPangoLayoutIter *
position_iter_at (NsPangoLayout *layout,
                  int            index)
{
  NsPangoLayoutIter *iter;

  ns_pango_layout_check_lines (layout);

  iter = layout->position_iter;
  if (!iter)
    {
      iter = layout->position_iter = g_slice_new (NsPangoLayoutIter);
      layout_iter_init (iter, layout);
    }
  else if (iter->line->start_index > index)
    layout_iter_start_line (iter, layout->lines, 0);
  else
    layout_iter_start_line (iter, iter->line_list_link, iter->line_index);

  return iter;
}

/**
 * ns_pango_layout_index_to_pos:
 * @layout: a `NsPangoLayout`
 * @index_: byte index within @layout
 * @pos: (out): rectangle in which to store the position of the grapheme
 *
 * Converts from an index within a `NsPangoLayout` to the onscreen position
 * corresponding to the grapheme at that index.
 *
 * The returns is represented as rectangle. Note that `pos->x` is
 * always the leading edge of the grapheme and `pos->x + pos->width` the
 * trailing edge of the grapheme. If the directionality of the grapheme
 * is right-to-left, then `pos->width` will be negative.
 */
void
ns_pango_layout_index_to_pos (NsPangoLayout    *layout,
                           int             index,
                           NsPangoRectangle *pos)
{
  NsPangoRectangle line_logical_rect = { 0, };
  NsPangoRectangle run_logical_rect = { 0, };
  NsPangoLayoutIter *iter;
  NsPangoLayoutLine *layout_line = NULL;
  int x_pos;

  g_return_if_fail (layout != NULL);
  g_return_if_fail (index >= 0);
  g_return_if_fail (pos != NULL);

  iter = position_iter_at (layout, index);

  if (!ITER_IS_INVALID (iter))
    {
      while (TRUE)
        {
          NsPangoLayoutLine *tmp_line = _ns_pango_layout_iter_get_line (iter);

          if (tmp_line->start_index > index)
            {
              /* index is in the paragraph delimiters, move to
               * end of previous line
               *
               * This shouldn’t occur in the first loop iteration as the first
               * line’s start_index should always be 0.
               */
              g_assert (layout_line != NULL);
              index = layout_line->start_index + layout_line->length;
              break;
            }

          ns_pango_layout_iter_get_line_extents (iter, NULL, &line_logical_rect);

          layout_line = tmp_line;

          if (layout_line->start_index + layout_line->length >= index)
            {
              do
                {
                  NsPangoLayoutRun *run = _ns_pango_layout_iter_get_run (iter);

                  ns_pango_layout_iter_get_run_extents (iter, NULL, &run_logical_rect);

                  if (!run)
                    break;

                  if (run->item->offset <= index && index < run->item->offset + run->item->length)
                    break;
                 }
               while (ns_pango_layout_iter_next_run (iter));

              if (layout_line->start_index + layout_line->length > index)
                break;
            }

          if (!ns_pango_layout_iter_next_line (iter))
            {
              index = layout_line->start_index + layout_line->length;
              break;
            }
        }

      pos->y = run_logical_rect.y;
      pos->height = run_logical_rect.height;

      ns_pango_layout_line_index_to_x (layout_line, index, 0, &x_pos);
      pos->x = line_logical_rect.x + x_pos;

      if (index < layout_line->start_index + layout_line->length)
        {
          ns_pango_layout_line_index_to_x (layout_line, index, 1, &x_pos);
          pos->width = (line_logical_rect.x + x_pos) - pos->x;
        }
      else
        pos->width = 0;
    }
}

static inline int
direction_simple (NsPangoDirection d)
{
  switch (d)
    {
    case NS_PANGO_DIRECTION_LTR :
    case NS_PANGO_DIRECTION_WEAK_LTR :
    case NS_PANGO_DIRECTION_TTB_RTL :
      return 1;
    case NS_PANGO_DIRECTION_RTL :
    case NS_PANGO_DIRECTION_WEAK_RTL :
    case NS_PANGO_DIRECTION_TTB_LTR :
      return -1;
    case NS_PANGO_DIRECTION_NEUTRAL :
      return 0;
    default:
      break;
    }
  /* not reached */
  return 0;
}

static NsPangoAlignment
get_alignment (NsPangoLayout     *layout,
               NsPangoLayoutLine *line)
{
  NsPangoAlignment alignment = layout->alignment;

  if (alignment != NS_PANGO_ALIGN_CENTER && line->layout->auto_dir &&
      direction_simple (line->resolved_dir) ==
      -direction_simple (ns_pango_context_get_base_dir (layout->context)))
    {
      if (alignment == NS_PANGO_ALIGN_LEFT)
        alignment = NS_PANGO_ALIGN_RIGHT;
      else if (alignment == NS_PANGO_ALIGN_RIGHT)
        alignment = NS_PANGO_ALIGN_LEFT;
    }

  return alignment;
}

static void
get_x_offset (NsPangoLayout     *layout,
              NsPangoLayoutLine *line,
              int              layout_width,
              int              line_width,
              int             *x_offset)
{
  NsPangoAlignment alignment = get_alignment (layout, line);
  gboolean rtl = ns_pango_context_get_base_dir (layout->context) == NS_PANGO_DIRECTION_RTL;
  int indent = line->is_paragraph_start ? MAX (layout->indent, 0) : MAX (-layout->indent, 0);

  if (layout_width == 0 && layout->width != 0)
    indent = 0;

  /* The indentation takes space at the start side of the line, and the line is
   * aligned in what is left, as CSS does for text-indent. */
  layout_width -= indent;

  /* Alignment */
  if (layout_width == 0 && layout->width != 0)
    *x_offset = 0;
  else if (alignment == NS_PANGO_ALIGN_RIGHT)
    *x_offset = layout_width - line_width;
  else if (alignment == NS_PANGO_ALIGN_CENTER) {
    *x_offset = (layout_width - line_width) / 2;
    /* hinting */
    if (((layout_width | line_width) & (NS_PANGO_SCALE - 1)) == 0)
      {
        *x_offset = NS_PANGO_UNITS_ROUND (*x_offset);
      }
  } else
    *x_offset = 0;

  if (*x_offset < 0 && line_width > layout_width)
    *x_offset = rtl ? layout_width - line_width : 0;

  if (!rtl)
    *x_offset += indent;
}

static void
ns_pango_layout_line_get_extents_and_height (NsPangoLayoutLine *line,
                                          NsPangoRectangle *ink,
                                          NsPangoRectangle *logical,
                                          int            *height);
static void
get_line_extents_layout_coords (NsPangoLayout     *layout,
                                NsPangoLayoutLine *line,
                                int              layout_width,
                                int              y_offset,
                                int             *baseline,
                                NsPangoRectangle  *line_ink_layout,
                                NsPangoRectangle  *line_logical_layout)
{
  int x_offset;
  /* Line extents in line coords (origin at line baseline) */
  NsPangoRectangle line_ink;
  NsPangoRectangle line_logical;
  gboolean first_line;
  int new_baseline;
  int height;

  if (layout->lines->data == line)
    first_line = TRUE;
  else
    first_line = FALSE;

  ns_pango_layout_line_get_extents_and_height (line, line_ink_layout ? &line_ink : NULL,
                                            &line_logical,
                                            &height);

  get_x_offset (layout, line, layout_width, line_logical.width, &x_offset);

  if (first_line || !baseline || layout->line_spacing == 0.0)
    new_baseline = y_offset - line_logical.y;
  else
    new_baseline = *baseline + layout->line_spacing * height;

  /* Convert the line's extents into layout coordinates */
  if (line_ink_layout)
    {
      *line_ink_layout = line_ink;
      line_ink_layout->x = line_ink.x + x_offset;
      line_ink_layout->y = new_baseline + line_ink.y;
    }

  if (line_logical_layout)
    {
      *line_logical_layout = line_logical;
      line_logical_layout->x = line_logical.x + x_offset;
      line_logical_layout->y = new_baseline + line_logical.y;
    }

  if (baseline)
    *baseline = new_baseline;
}

/* if non-NULL line_extents returns a list of line extents
 * in layout coordinates
 */
static void
ns_pango_layout_get_extents_internal (NsPangoLayout    *layout,
                                   NsPangoRectangle *ink_rect,
                                   NsPangoRectangle *logical_rect,
                                   Extents        **line_extents)
{
  GSList *line_list;
  int y_offset = 0;
  int width;
  gboolean need_width = FALSE;
  int line_index = 0;
  int baseline;

  g_return_if_fail (layout != NULL);

  ns_pango_layout_check_lines (layout);

  if (ink_rect && layout->ink_rect_cached)
    {
      *ink_rect = layout->ink_rect;
      ink_rect = NULL;
    }
  if (logical_rect && layout->logical_rect_cached)
    {
      *logical_rect = layout->logical_rect;
      logical_rect = NULL;
    }
  if (!ink_rect && !logical_rect && !line_extents)
    return;

  /* When we are not wrapping, we need the overall width of the layout to
   * figure out the x_offsets of each line. However, we only need the
   * x_offsets if we are computing the ink_rect or individual line extents.
   */
  width = layout->width;

  if (layout->auto_dir)
    {
      /* If one of the lines of the layout is not left aligned, then we need
       * the width of the layout to calculate line x-offsets; this requires
       * looping through the lines for layout->auto_dir.
       */
      line_list = layout->lines;
      while (line_list && !need_width)
        {
          NsPangoLayoutLine *line = line_list->data;

          if (get_alignment (layout, line) != NS_PANGO_ALIGN_LEFT)
            need_width = TRUE;

          line_list = line_list->next;
        }
    }
  else if (layout->alignment != NS_PANGO_ALIGN_LEFT)
    need_width = TRUE;

  if (width == -1 && need_width && (ink_rect || line_extents))
    {
      NsPangoRectangle overall_logical;

      ns_pango_layout_get_extents_internal (layout, NULL, &overall_logical, NULL);
      width = overall_logical.width;
    }

  if (logical_rect)
    {
      logical_rect->x = 0;
      logical_rect->y = 0;
      logical_rect->width = 0;
      logical_rect->height = 0;
    }


  if (line_extents && layout->line_count > 0)
    {
      *line_extents = g_malloc (sizeof (Extents) * layout->line_count);
    }

  baseline = 0;
  line_list = layout->lines;
  while (line_list)
    {
      NsPangoLayoutLine *line = line_list->data;
      /* Line extents in layout coords (origin at 0,0 of the layout) */
      NsPangoRectangle line_ink_layout;
      NsPangoRectangle line_logical_layout;

      int new_pos;

      /* This block gets the line extents in layout coords */
      {
        get_line_extents_layout_coords (layout, line,
                                        width, y_offset,
                                        &baseline,
                                        ink_rect ? &line_ink_layout : NULL,
                                        &line_logical_layout);

        if (line_extents && layout->line_count > 0)
          {
            Extents *ext = &(*line_extents)[line_index];
            ext->baseline = baseline;
            ext->ink_rect = line_ink_layout;
            ext->logical_rect = line_logical_layout;
          }
      }

      if (ink_rect)
        {
          /* Compute the union of the current ink_rect with
           * line_ink_layout
           */

          if (line_list == layout->lines)
            {
              *ink_rect = line_ink_layout;
            }
          else
            {
              new_pos = MIN (ink_rect->x, line_ink_layout.x);
              ink_rect->width =
                MAX (ink_rect->x + ink_rect->width,
                     line_ink_layout.x + line_ink_layout.width) - new_pos;
              ink_rect->x = new_pos;

              new_pos = MIN (ink_rect->y, line_ink_layout.y);
              ink_rect->height =
                MAX (ink_rect->y + ink_rect->height,
                     line_ink_layout.y + line_ink_layout.height) - new_pos;
              ink_rect->y = new_pos;
            }
        }

      if (logical_rect)
        {
          if (layout->width == -1)
            {
              /* When no width is set on layout, we can just compute the max of the
               * line lengths to get the horizontal extents ... logical_rect.x = 0.
               */
              logical_rect->width = MAX (logical_rect->width, line_logical_layout.width);
            }
          else
            {
              /* When a width is set, we have to compute the union of the horizontal
               * extents of all the lines.
               */
              if (line_list == layout->lines)
                {
                  logical_rect->x = line_logical_layout.x;
                  logical_rect->width = line_logical_layout.width;
                }
              else
                {
                  new_pos = MIN (logical_rect->x, line_logical_layout.x);
                  logical_rect->width =
                    MAX (logical_rect->x + logical_rect->width,
                         line_logical_layout.x + line_logical_layout.width) - new_pos;
                  logical_rect->x = new_pos;

                }
            }

          logical_rect->height = line_logical_layout.y + line_logical_layout.height - logical_rect->y;
        }

      y_offset = line_logical_layout.y + line_logical_layout.height + layout->spacing;
      line_list = line_list->next;
      line_index ++;
    }

  if (ink_rect)
    {
      layout->ink_rect = *ink_rect;
      layout->ink_rect_cached = TRUE;
    }
  if (logical_rect)
    {
      layout->logical_rect = *logical_rect;
      layout->logical_rect_cached = TRUE;
    }
}

/**
 * ns_pango_layout_get_extents:
 * @layout: a `NsPangoLayout`
 * @ink_rect: (out) (optional): rectangle used to store the extents of the
 *   layout as drawn
 * @logical_rect: (out) (optional):rectangle used to store the logical
 *   extents of the layout
 *
 * Computes the logical and ink extents of @layout.
 *
 * Logical extents are usually what you want for positioning things. Note
 * that both extents may have non-zero x and y. You may want to use those
 * to offset where you render the layout. Not doing that is a very typical
 * bug that shows up as right-to-left layouts not being correctly positioned
 * in a layout with a set width.
 *
 * The extents are given in layout coordinates and in Pango units; layout
 * coordinates begin at the top left corner of the layout.
 */
void
ns_pango_layout_get_extents (NsPangoLayout    *layout,
                          NsPangoRectangle *ink_rect,
                          NsPangoRectangle *logical_rect)
{
  g_return_if_fail (layout != NULL);

  ns_pango_layout_get_extents_internal (layout, ink_rect, logical_rect, NULL);
}

/**
 * ns_pango_layout_get_pixel_extents:
 * @layout: a `NsPangoLayout`
 * @ink_rect: (out) (optional): rectangle used to store the extents of the
 *   layout as drawn
 * @logical_rect: (out) (optional): rectangle used to store the logical
 *   extents of the layout
 *
 * Computes the logical and ink extents of @layout in device units.
 *
 * This function just calls [method@Pango.Layout.get_extents] followed by
 * two [func@extents_to_pixels] calls, rounding @ink_rect and @logical_rect
 * such that the rounded rectangles fully contain the unrounded one (that is,
 * passes them as first argument to [func@Pango.extents_to_pixels]).
 */
void
ns_pango_layout_get_pixel_extents (NsPangoLayout    *layout,
                                NsPangoRectangle *ink_rect,
                                NsPangoRectangle *logical_rect)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  ns_pango_layout_get_extents (layout, ink_rect, logical_rect);
  ns_pango_extents_to_pixels (ink_rect, NULL);
  ns_pango_extents_to_pixels (logical_rect, NULL);
}

/**
 * ns_pango_layout_get_size:
 * @layout: a `NsPangoLayout`
 * @width: (out) (optional): location to store the logical width
 * @height: (out) (optional): location to store the logical height
 *
 * Determines the logical width and height of a `NsPangoLayout` in Pango
 * units.
 *
 * This is simply a convenience function around [method@Pango.Layout.get_extents].
 */
void
ns_pango_layout_get_size (NsPangoLayout *layout,
                       int         *width,
                       int         *height)
{
  NsPangoRectangle logical_rect;

  ns_pango_layout_get_extents (layout, NULL, &logical_rect);

  if (width)
    *width = logical_rect.width;
  if (height)
    *height = logical_rect.height;
}

/**
 * ns_pango_layout_get_pixel_size:
 * @layout: a `NsPangoLayout`
 * @width: (out) (optional): location to store the logical width
 * @height: (out) (optional): location to store the logical height
 *
 * Determines the logical width and height of a `NsPangoLayout` in device
 * units.
 *
 * [method@Pango.Layout.get_size] returns the width and height
 * scaled by %NS_PANGO_SCALE. This is simply a convenience function
 * around [method@Pango.Layout.get_pixel_extents].
 */
void
ns_pango_layout_get_pixel_size (NsPangoLayout *layout,
                             int         *width,
                             int         *height)
{
  NsPangoRectangle logical_rect;

  ns_pango_layout_get_extents_internal (layout, NULL, &logical_rect, NULL);
  ns_pango_extents_to_pixels (&logical_rect, NULL);

  if (width)
    *width = logical_rect.width;
  if (height)
    *height = logical_rect.height;
}

/**
 * ns_pango_layout_get_baseline:
 * @layout: a `NsPangoLayout`
 *
 * Gets the Y position of baseline of the first line in @layout.
 *
 * Returns: baseline of first line, from top of @layout
 *
 * Since: 1.22
 */
int
ns_pango_layout_get_baseline (NsPangoLayout *layout)
{
  int baseline;
  Extents *extents = NULL;

  /* XXX this is kinda inefficient */
  ns_pango_layout_get_extents_internal (layout, NULL, NULL, &extents);
  baseline = extents ? extents[0].baseline : 0;

  g_free (extents);

  return baseline;
}

static void
ns_pango_layout_clear_lines (NsPangoLayout *layout)
{
  if (layout->position_iter)
    {
      g_free (layout->position_iter->line_extents);
      ns_pango_layout_line_unref (layout->position_iter->line);
      g_slice_free (NsPangoLayoutIter, layout->position_iter);
      layout->position_iter = NULL;
    }

  if (layout->lines)
    {
      GSList *tmp_list = layout->lines;
      while (tmp_list)
        {
          NsPangoLayoutLine *line = tmp_list->data;
          tmp_list = tmp_list->next;

          line->layout = NULL;
          ns_pango_layout_line_unref (line);
        }

      g_slist_free (layout->lines);
      layout->lines = NULL;
      layout->line_count = 0;
    }

  layout->unknown_glyphs_count = -1;
  layout->logical_rect_cached = FALSE;
  layout->ink_rect_cached = FALSE;
  layout->strut_rect_cached = FALSE;
  layout->is_ellipsized = FALSE;
  layout->is_wrapped = FALSE;
}


/*****************
 * Line Breaking *
 *****************/

static void shape_tab (NsPangoLayoutLine  *line,
                       LastTabState     *tab_state,
                       ItemProperties   *properties,
                       int               current_width,
                       NsPangoItem        *item,
                       NsPangoGlyphString *glyphs);

static void
free_run (NsPangoLayoutRun *run, gpointer data)
{
  gboolean free_item = data != NULL;
  if (free_item)
    ns_pango_item_free (run->item);

  ns_pango_glyph_string_free (run->glyphs);
  g_slice_free (NsPangoLayoutRun, run);
}

static NsPangoItem *
uninsert_run (NsPangoLayoutLine *line)
{
  NsPangoLayoutRun *run;
  NsPangoItem *item;

  GSList *tmp_node = line->runs;

  run = tmp_node->data;
  item = run->item;

  line->runs = tmp_node->next;
  line->length -= item->length;

  g_slist_free_1 (tmp_node);
  free_run (run, (gpointer)FALSE);

  return item;
}

static void
ensure_tab_width (NsPangoLayout *layout)
{
  if (layout->tab_width == -1)
    {
      /* Find out how wide 8 spaces are in the context's default
       * font. Utter performance killer. :-(
       */
      NsPangoGlyphString *glyphs = ns_pango_glyph_string_new ();
      NsPangoItem *item;
      GList *items;
      NsPangoAttribute *attr;
      NsPangoAttrList *layout_attrs;
      NsPangoAttrList tmp_attrs;
      NsPangoFontDescription *font_desc = ns_pango_font_description_copy_static (ns_pango_context_get_font_description (layout->context));
      NsPangoLanguage *language = NULL;
      NsPangoShapeFlags shape_flags = NS_PANGO_SHAPE_NONE;
      const char *eight_spaces = "        ";

      if (ns_pango_context_get_round_glyph_positions (layout->context))
        shape_flags |= NS_PANGO_SHAPE_ROUND_POSITIONS;

      layout_attrs = ns_pango_layout_get_effective_attributes (layout);
      if (layout_attrs)
        {
          NsPangoAttrIterator iter;

          _ns_pango_attr_list_get_iterator (layout_attrs, &iter);
          ns_pango_attr_iterator_get_font (&iter, font_desc, &language, NULL);
          _ns_pango_attr_iterator_destroy (&iter);
        }

      _ns_pango_attr_list_init (&tmp_attrs);

      attr = ns_pango_attr_font_desc_new (font_desc);
      ns_pango_font_description_free (font_desc);
      ns_pango_attr_list_insert_before (&tmp_attrs, attr);

      if (language)
        {
          attr = ns_pango_attr_language_new (language);
          ns_pango_attr_list_insert_before (&tmp_attrs, attr);
        }

      items = ns_pango_itemize (layout->context, " ", 0, 1, &tmp_attrs, NULL);

      if (layout_attrs != layout->attrs)
        {
          ns_pango_attr_list_unref (layout_attrs);
          layout_attrs = NULL;
        }
      _ns_pango_attr_list_destroy (&tmp_attrs);

      item = items->data;
      ns_pango_shape_with_flags (eight_spaces, 8, eight_spaces, 8, &item->analysis, glyphs, shape_flags);

      ns_pango_item_free (item);
      g_list_free (items);

      layout->tab_width = ns_pango_glyph_string_get_width (glyphs);

      ns_pango_glyph_string_free (glyphs);

      /* We need to make sure the tab_width is > 0 so finding tab positions
       * terminates. This check should be necessary only under extreme
       * problems with the font.
       */
      if (layout->tab_width <= 0)
        layout->tab_width = 50 * NS_PANGO_SCALE; /* pretty much arbitrary */
    }
}

static void
get_tab_pos (NsPangoLayoutLine *line,
             int              index,
             int             *tab_pos,
             NsPangoTabAlign   *alignment,
             gunichar        *decimal,
             gboolean        *is_default)
{
  NsPangoLayout *layout = line->layout;
  int n_tabs;
  gboolean in_pixels;
  int offset = 0;

  if (layout->alignment != NS_PANGO_ALIGN_CENTER)
    {
      if (line->is_paragraph_start && layout->indent >= 0)
        offset = layout->indent;
      else if (!line->is_paragraph_start && layout->indent < 0)
        offset = - layout->indent;
    }

  if (layout->tabs)
    {
      n_tabs = ns_pango_tab_array_get_size (layout->tabs);
      in_pixels = ns_pango_tab_array_get_positions_in_pixels (layout->tabs);
      *is_default = FALSE;
    }
  else
    {
      n_tabs = 0;
      in_pixels = FALSE;
      *is_default = TRUE;
    }

  if (index < n_tabs)
    {
      ns_pango_tab_array_get_tab (layout->tabs, index, alignment, tab_pos);

      if (in_pixels)
        *tab_pos *= NS_PANGO_SCALE;

      *decimal = ns_pango_tab_array_get_decimal_point (layout->tabs, index);
    }
  else if (n_tabs > 0)
    {
      /* Extrapolate tab position, repeating the last tab gap to infinity. */
      int last_pos = 0;
      int next_to_last_pos = 0;
      int tab_width;

      ns_pango_tab_array_get_tab (layout->tabs, n_tabs - 1, alignment, &last_pos);
      *decimal = ns_pango_tab_array_get_decimal_point (layout->tabs, n_tabs - 1);

      if (n_tabs > 1)
        ns_pango_tab_array_get_tab (layout->tabs, n_tabs - 2, NULL, &next_to_last_pos);
      else
        next_to_last_pos = 0;

      if (in_pixels)
        {
          next_to_last_pos *= NS_PANGO_SCALE;
          last_pos *= NS_PANGO_SCALE;
        }

      if (last_pos > next_to_last_pos)
        tab_width = last_pos - next_to_last_pos;
      else
        tab_width = layout->tab_width;

      *tab_pos = last_pos + tab_width * (index - n_tabs + 1);
    }
  else
    {
      /* No tab array set, so use default tab width */
      *tab_pos = layout->tab_width * index;
      *alignment = NS_PANGO_TAB_LEFT;
      *decimal = 0;
    }

  *tab_pos -= offset;
}

static void
ensure_decimal (NsPangoLayout *layout)
{
  if (layout->decimal == 0)
    {
#ifndef __BIONIC__
      layout->decimal = g_utf8_get_char (localeconv ()->decimal_point);
#else
      layout->decimal = g_utf8_get_char (".");
#endif
    }
}

struct _LastTabState {
  NsPangoGlyphString *glyphs;
  int index;
  int width;
  int pos;
  NsPangoTabAlign align;
  gunichar decimal;
};

static void
shape_tab (NsPangoLayoutLine  *line,
           LastTabState     *tab_state,
           ItemProperties   *properties,
           int               current_width,
           NsPangoItem        *item,
           NsPangoGlyphString *glyphs)
{
  int i, space_width;
  int tab_pos;
  NsPangoTabAlign tab_align;
  gunichar tab_decimal;

  ns_pango_glyph_string_set_size (glyphs, 1);

  if (properties->showing_space)
    glyphs->glyphs[0].glyph = NS_PANGO_GET_UNKNOWN_GLYPH ('\t');
  else
    glyphs->glyphs[0].glyph = NS_PANGO_GLYPH_EMPTY;

  glyphs->glyphs[0].geometry.x_offset = 0;
  glyphs->glyphs[0].geometry.y_offset = 0;
  glyphs->glyphs[0].attr = (NsPangoGlyphVisAttr) { .is_cluster_start = 1 };

  glyphs->log_clusters[0] = 0;

  ensure_tab_width (line->layout);
  space_width = line->layout->tab_width / 8;

  for (i = tab_state->index; ; i++)
    {
      gboolean is_default;

      get_tab_pos (line, i, &tab_pos, &tab_align, &tab_decimal, &is_default);

      /* Make sure there is at least a space-width of space between
       * tab-aligned text and the text before it. However, only do
       * this if no tab array is set on the layout, ie. using default
       * tab positions. If the user has set tab positions, respect it
       * to the pixel.
       */
      if (tab_pos >= current_width + (is_default ? space_width : 1))
        {
          glyphs->glyphs[0].geometry.width = tab_pos - current_width;
          break;
        }
    }

  if (tab_decimal == 0)
    {
      ensure_decimal (line->layout);
      tab_decimal = line->layout->decimal;
    }

  tab_state->glyphs = glyphs;
  tab_state->index = i;
  tab_state->width = current_width;
  tab_state->pos = tab_pos;
  tab_state->align = tab_align;
  tab_state->decimal = tab_decimal;
}

static inline gboolean
can_break_at (NsPangoLayout   *layout,
              gint           offset,
              NsPangoWrapMode  wrap)
{
  if (offset == layout->n_chars)
    return TRUE;
  else if (wrap == NS_PANGO_WRAP_NONE)
    return FALSE;
  else if (wrap == NS_PANGO_WRAP_CHAR)
    return layout->log_attrs[offset].is_char_break;
  else
    return layout->log_attrs[offset].is_line_break;
}

static inline gboolean
can_break_in (NsPangoLayout *layout,
              int          start_offset,
              int          num_chars,
              gboolean     allow_break_at_start)
{
  int i;

  for (i = allow_break_at_start ? 0 : 1; i < num_chars; i++)
    if (can_break_at (layout, start_offset + i, layout->wrap))
      return TRUE;

  return FALSE;
}

static inline void
distribute_letter_spacing (int  letter_spacing,
                           int *space_left,
                           int *space_right)
{
  *space_left = letter_spacing / 2;
  /* hinting */
  if ((letter_spacing & (NS_PANGO_SCALE - 1)) == 0)
    {
      *space_left = NS_PANGO_UNITS_ROUND (*space_left);
    }
  *space_right = letter_spacing - *space_left;
}

typedef enum
{
  BREAK_NONE_FIT,
  BREAK_SOME_FIT,
  BREAK_ALL_FIT,
  BREAK_EMPTY_FIT,
  BREAK_LINE_SEPARATOR
} BreakResult;

typedef struct
{
  int byte_offset;
  int char_offset;
  int glyph_index;
  guint unsafe_to_break : 1;
  guint unsafe_to_concat : 1;
} GlyphBoundary;

struct _ParaBreakState
{
  /* maintained per layout */
  int line_height;              /* Estimate of height of current line; < 0 is no estimate */
  int remaining_height;         /* Remaining height of the layout;  only defined if layout->height >= 0 */

  /* maintained per paragraph */
  NsPangoAttrList *attrs;         /* Attributes being used for itemization */
  GList *items;                 /* This paragraph turned into items */
  NsPangoDirection base_dir;      /* Current resolved base direction */
  int line_of_par;              /* Line of the paragraph, starting at 1 for first line */
  gboolean continues;

  NsPangoGlyphString *glyphs;     /* Glyphs for the first item in state->items */
  GlyphBoundary *boundaries;
  int n_boundaries;
  int glyph_offset;
  int glyph_start_offset;
  int glyph_length;
  int glyph_num_chars;
  gboolean can_reuse;
  gboolean disable_reuse;
  gboolean has_emphasis;
  int start_offset;             /* Character offset of first item in state->items in layout->text */
  ItemProperties properties;    /* Properties for the first item in state->items */
  int *log_widths;              /* Logical widths for first item in state->items.. */
  int num_log_widths;           /* Length of log_widths */
  gint64 item_width;            /* Logical width of the remaining portion of the first item */
  int log_widths_offset;        /* Offset into log_widths to the point corresponding
                                 * to the remaining portion of the first item */

  int line_start_index;         /* Start index (byte offset) of line in layout->text */
  int line_start_offset;        /* Character offset of line in layout->text */

  /* maintained per line */
  int line_width;               /* Goal width of line currently processing; < 0 is infinite */
  int remaining_width;          /* Amount of space remaining on line; < 0 is infinite */

  int hyphen_width;             /* How much space a hyphen will take */

  GList *baseline_shifts;

  NsPangoAttrList *break_spaces;

  LastTabState last_tab;
};

#define MAX_BREAK_SPACE (1 << 29)

static int
break_space_at (const NsPangoAttrList *break_spaces,
                int                    index,
                gboolean               left)
{
  NsPangoAttrType type = left ? NS_PANGO_ATTR_BREAK_SPACE_LEFT
                              : NS_PANGO_ATTR_BREAK_SPACE_RIGHT;
  gint64 space = 0;

  if (!break_spaces || !break_spaces->attributes)
    return 0;

  for (guint i = 0; i < break_spaces->attributes->len; i++)
    {
      const NsPangoAttribute *attr = g_ptr_array_index (break_spaces->attributes, i);

      if (attr->klass->type == type &&
          (gint64) attr->start_index < index && (gint64) attr->end_index > index)
        space += MAX (((const NsPangoAttrInt *) attr)->value, 0);
    }

  return (int) MIN (space, MAX_BREAK_SPACE);
}


static gboolean
should_ellipsize_current_line (NsPangoLayout    *layout,
                               ParaBreakState *state);

static void
get_decimal_prefix_width (NsPangoItem        *item,
                          NsPangoGlyphString *glyphs,
                          const char       *text,
                          gunichar          decimal,
                          int              *width,
                          gboolean         *found)
{
  NsPangoGlyphItem glyph_item = { item, glyphs, 0, 0, 0 };
  int *log_widths;
  int i;
  const char *p;

  log_widths = g_new (int, item->num_chars);

  ns_pango_glyph_item_get_logical_widths (&glyph_item, text, log_widths);

  *width = 0;
  *found = FALSE;

  for (i = 0, p = text + item->offset; i < item->num_chars; i++, p = g_utf8_next_char (p))
    {
      if (g_utf8_get_char (p) == decimal)
        {
          *width += log_widths[i] / 2;
          *found = TRUE;
          break;
        }

      *width += log_widths[i];
    }

  g_free (log_widths);
}

static int
line_width (ParaBreakState  *state,
            NsPangoLayoutLine *line)
{
  GSList *l;
  int i;
  int width = 0;

  if (state->remaining_width > -1)
    return state->line_width - state->remaining_width;

  /* Compute the width of the line currently - inefficient, but easier
   * than keeping the current width of the line up to date everywhere
   */
  for (l = line->runs; l; l = l->next)
    {
      NsPangoLayoutRun *run = l->data;

      for (i = 0; i < run->glyphs->num_glyphs; i++)
        width += run->glyphs->glyphs[i].geometry.width;
    }

  return width;
}

static NsPangoGlyphString *
shape_run (NsPangoLayoutLine *line,
           ParaBreakState  *state,
           NsPangoItem       *item)
{
  NsPangoLayout *layout = line->layout;
  NsPangoGlyphString *glyphs = ns_pango_glyph_string_new ();

  if (layout->text[item->offset] == '\t')
    shape_tab (line, &state->last_tab, &state->properties, line_width (state, line), item, glyphs);
  else
    {
      NsPangoShapeFlags shape_flags = NS_PANGO_SHAPE_NONE;

      if (ns_pango_context_get_round_glyph_positions (layout->context))
        shape_flags |= NS_PANGO_SHAPE_ROUND_POSITIONS;

      if (state->properties.shape_set)
        {
          _ns_pango_shape_shape (layout->text + item->offset, item->num_chars,
                              state->properties.shape_ink_rect, state->properties.shape_logical_rect,
                              glyphs);
          if (item->analysis.level % 2)
            for (int i = 0, j = glyphs->num_glyphs - 1; i < j; i++, j--)
              {
                int cluster = glyphs->log_clusters[i];

                glyphs->log_clusters[i] = glyphs->log_clusters[j];
                glyphs->log_clusters[j] = cluster;
              }
        }
      else
        ns_pango_shape_item (item,
                          layout->text, layout->length,
                          layout->log_attrs + state->start_offset,
                          glyphs,
                          shape_flags);

      if (state->properties.letter_spacing)
        {
          NsPangoGlyphItem glyph_item;

          glyph_item.item = item;
          glyph_item.glyphs = glyphs;

          ns_pango_glyph_item_letter_space (&glyph_item,
                                         layout->text,
                                         layout->log_attrs + state->start_offset,
                                         state->properties.letter_spacing);
        }

      if (state->properties.word_spacing)
        {
          NsPangoGlyphItem glyph_item;

          glyph_item.item = item;
          glyph_item.glyphs = glyphs;

          ns_pango_glyph_item_word_space (&glyph_item,
                                         layout->text,
                                         state->properties.word_spacing);
        }

      if (state->last_tab.glyphs != NULL)
        {
          int w;

          g_assert (state->last_tab.glyphs->num_glyphs == 1);

          /* Update the width of the current tab to position this run properly */

          w = state->last_tab.pos - state->last_tab.width;

          if (state->last_tab.align == NS_PANGO_TAB_RIGHT)
            w -= ns_pango_glyph_string_get_width (glyphs);
          else if (state->last_tab.align == NS_PANGO_TAB_CENTER)
            w -= ns_pango_glyph_string_get_width (glyphs) / 2;
          else if (state->last_tab.align == NS_PANGO_TAB_DECIMAL)
            {
              int width;
              gboolean found;

              get_decimal_prefix_width (item, glyphs, layout->text, state->last_tab.decimal, &width, &found);

              w -= width;
            }

          state->last_tab.glyphs->glyphs[0].geometry.width = MAX (w, 0);
        }
    }

  return glyphs;
}

static void
clear_glyph_cache (ParaBreakState *state)
{
  g_clear_pointer (&state->glyphs, ns_pango_glyph_string_free);
  g_clear_pointer (&state->boundaries, g_free);
  state->n_boundaries = 0;
}

static NsPangoGlyphString *
steal_glyph_cache (ParaBreakState *state)
{
  NsPangoGlyphString *glyphs = g_steal_pointer (&state->glyphs);

  g_clear_pointer (&state->boundaries, g_free);
  state->n_boundaries = 0;

  return glyphs;
}

static gboolean
can_reuse_glyphs (NsPangoLayout    *layout,
                  ParaBreakState *state,
                  NsPangoItem      *item)
{
  if (state->properties.shape_set ||
      state->properties.letter_spacing ||
      item->analysis.gravity != NS_PANGO_GRAVITY_SOUTH ||
      (item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN) ||
      layout->text[item->offset] == '\t' ||
      layout->ellipsize != NS_PANGO_ELLIPSIZE_NONE ||
      (state->last_tab.glyphs && state->last_tab.align != NS_PANGO_TAB_LEFT))
    return FALSE;

  /* Broken syllables can get different dotted circles when shaped as a
   * fragment, and moving an Arabic fragment's start changes the joining
   * context, even where HarfBuzz marks both boundaries safe. Reuse is limited
   * to the common alphabetic scripts; everything else is shaped again whole.
   */
  switch (item->analysis.script)
    {
    case NS_PANGO_SCRIPT_COMMON:
    case NS_PANGO_SCRIPT_INHERITED:
    case NS_PANGO_SCRIPT_LATIN:
    case NS_PANGO_SCRIPT_GREEK:
    case NS_PANGO_SCRIPT_CYRILLIC:
    case NS_PANGO_SCRIPT_HEBREW:
      break;

    case NS_PANGO_SCRIPT_ARABIC:
    default:
      return FALSE;
    }

  for (GSList *l = item->analysis.extra_attrs; l; l = l->next)
    {
      NsPangoAttribute *attr = l->data;

      if (attr->klass->type == NS_PANGO_ATTR_TEXT_TRANSFORM &&
          ((NsPangoAttrInt *) attr)->value != NS_PANGO_TEXT_TRANSFORM_NONE)
        return FALSE;
    }

  return TRUE;
}

static void
ensure_glyph_boundaries (NsPangoLayout    *layout,
                         ParaBreakState *state,
                         gboolean        rtl)
{
  NsPangoGlyphString *glyphs = state->glyphs;
  const char *text = layout->text + state->glyph_offset;
  int byte_offset = 0;
  int char_offset = 0;
  int i = rtl ? glyphs->num_glyphs - 1 : 0;
  int step = rtl ? -1 : 1;

  if (state->boundaries)
    return;

  state->boundaries = g_new (GlyphBoundary, glyphs->num_glyphs + 1);
  state->n_boundaries = 0;

  while (i >= 0 && i < glyphs->num_glyphs)
    {
      GlyphBoundary *boundary = &state->boundaries[state->n_boundaries++];
      int cluster = glyphs->log_clusters[i];

      while (byte_offset < cluster)
        {
          byte_offset = g_utf8_next_char (text + byte_offset) - text;
          char_offset++;
        }

      *boundary = (GlyphBoundary) { cluster, char_offset, rtl ? i + 1 : i, FALSE, FALSE };
      do
        {
          boundary->unsafe_to_break |= glyphs->glyphs[i].attr.unsafe_to_break;
          boundary->unsafe_to_concat |= glyphs->glyphs[i].attr.unsafe_to_concat;
          i += step;
        }
      while (i >= 0 && i < glyphs->num_glyphs && glyphs->log_clusters[i] == cluster);
    }

  state->boundaries[state->n_boundaries++] = (GlyphBoundary) {
    state->glyph_length, state->glyph_num_chars, rtl ? 0 : glyphs->num_glyphs, FALSE, FALSE
  };
}

static int
find_glyph_boundary (ParaBreakState *state,
                     int             byte_offset)
{
  int left = 0;
  int right = state->n_boundaries;

  while (left < right)
    {
      int mid = left + (right - left) / 2;

      if (state->boundaries[mid].byte_offset < byte_offset)
        left = mid + 1;
      else
        right = mid;
    }

  return left;
}

static gboolean
boundary_is_safe (ParaBreakState *state,
                  int             boundary,
                  int             byte_offset)
{
  return boundary < state->n_boundaries &&
         state->boundaries[boundary].byte_offset == byte_offset &&
         (byte_offset == 0 || byte_offset == state->glyph_length ||
          !state->boundaries[boundary].unsafe_to_break);
}

static NsPangoGlyphString *
copy_glyph_range (NsPangoGlyphString *source,
                  int               first,
                  int               last,
                  int               byte_offset)
{
  NsPangoGlyphString *glyphs = ns_pango_glyph_string_new ();

  ns_pango_glyph_string_set_size (glyphs, last - first);
  memcpy (glyphs->glyphs, source->glyphs + first,
          (last - first) * sizeof (NsPangoGlyphInfo));
  for (int i = first; i < last; i++)
    glyphs->log_clusters[i - first] = source->log_clusters[i] - byte_offset;

  return glyphs;
}

static gboolean
find_concat_boundary (NsPangoGlyphString *glyphs,
                      int               byte_offset,
                      gboolean          rtl,
                      int              *glyph_index)
{
  gboolean found = FALSE;

  for (int i = 0; i < glyphs->num_glyphs; i++)
    {
      if (glyphs->log_clusters[i] != byte_offset)
        continue;

      if (glyphs->glyphs[i].attr.unsafe_to_concat)
        return FALSE;

      if (!found || rtl)
        *glyph_index = rtl ? i + 1 : i;
      found = TRUE;
    }

  return found;
}

static NsPangoGlyphString *
shape_repair (NsPangoLayoutLine *line,
              ParaBreakState  *state,
              NsPangoItem       *item,
              int              start,
              int              end,
              int              start_char,
              int              end_char)
{
  NsPangoLayout *layout = line->layout;
  NsPangoItem repair = *item;
  NsPangoGlyphString *glyphs = ns_pango_glyph_string_new ();
  NsPangoShapeFlags flags = NS_PANGO_SHAPE_NONE;

  repair.offset = state->glyph_offset + start;
  repair.length = end - start;
  repair.num_chars = end_char - start_char;
  repair.analysis.flags &= ~NS_PANGO_ANALYSIS_FLAG_HAS_CHAR_OFFSET;
  if (repair.offset != item->offset)
    flags |= NS_PANGO_SHAPE_NOT_START_OF_PARAGRAPH;
  if (repair.offset + repair.length != item->offset + item->length)
    {
      flags |= NS_PANGO_SHAPE_NOT_END_OF_PARAGRAPH;
      repair.analysis.flags &= ~NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN;
    }
  if (ns_pango_context_get_round_glyph_positions (layout->context))
    flags |= NS_PANGO_SHAPE_ROUND_POSITIONS;

  ns_pango_shape_item (&repair, layout->text, layout->length,
                    layout->log_attrs + state->glyph_start_offset + start_char,
                    glyphs, flags);

  /* shape_run adds word spacing after shaping, and the glyphs reused around
   * this piece already carry it, so the piece has to as well. It goes on each
   * word separator's own cluster, so a piece gets the same as it would have
   * had inside the whole fragment.
   */
  if (state->properties.word_spacing)
    {
      NsPangoGlyphItem glyph_item = { &repair, glyphs, 0, 0, 0 };

      ns_pango_glyph_item_word_space (&glyph_item, layout->text,
                                      state->properties.word_spacing);
    }

  return glyphs;
}

static void
append_glyph_range (NsPangoGlyphString *dest,
                    NsPangoGlyphString *source,
                    int               first,
                    int               last,
                    int               cluster_delta)
{
  int offset = dest->num_glyphs;

  ns_pango_glyph_string_set_size (dest, offset + last - first);
  memcpy (dest->glyphs + offset, source->glyphs + first,
          (last - first) * sizeof (NsPangoGlyphInfo));
  for (int i = first; i < last; i++)
    dest->log_clusters[offset + i - first] = source->log_clusters[i] + cluster_delta;
}

static NsPangoGlyphString *
repair_run_fragment (NsPangoLayoutLine *line,
                     ParaBreakState  *state,
                     NsPangoItem       *item,
                     int              a,
                     int              b,
                     gboolean         repair_start,
                     gboolean         repair_end)
{
  int start = item->offset - state->glyph_offset;
  int end = start + item->length;
  int start_char = state->start_offset - state->glyph_start_offset;
  int end_char = start_char + item->num_chars;
  int left = a;
  int right = b;
  int left_step = 1;
  int right_step = 1;
  gboolean rtl = item->analysis.level & 1;
  NsPangoGlyphString *prefix = NULL;
  NsPangoGlyphString *suffix = NULL;
  NsPangoGlyphString *result = NULL;
  int prefix_end = 0;

  while (TRUE)
    {
      if (repair_start && !prefix)
        {
          left = MIN (left + left_step, b);
          while (left < b && state->boundaries[left].unsafe_to_concat)
            left++;
          left_step = MIN (left_step, (b - a) / 2) * 2;
          left_step = MAX (left_step, 1);
        }
      if (repair_end && !suffix)
        {
          right = MAX (right - right_step, a);
          while (right > a && state->boundaries[right].unsafe_to_concat)
            right--;
          right_step = MIN (right_step, (b - a) / 2) * 2;
          right_step = MAX (right_step, 1);
        }

      if (left >= right ||
          (repair_start && left + 1 >= right) ||
          state->boundaries[left].byte_offset < start ||
          state->boundaries[right].byte_offset > end)
        break;

      if (repair_start && !prefix)
        {
          int probe_end = state->boundaries[left + 1].byte_offset;
          int probe_chars = state->boundaries[left + 1].char_offset;
          NsPangoGlyphString *probe;

          probe = shape_repair (line, state, item, start, probe_end, start_char, probe_chars);
          if (find_concat_boundary (probe, state->boundaries[left].byte_offset - start,
                                    rtl, &prefix_end))
            prefix = probe;
          else
            ns_pango_glyph_string_free (probe);
        }
      if (repair_end && !suffix)
        {
          NsPangoGlyphString *probe;
          int edge;

          probe = shape_repair (line, state, item,
                                state->boundaries[right].byte_offset, end,
                                state->boundaries[right].char_offset, end_char);
          if (find_concat_boundary (probe, 0, rtl, &edge) &&
              edge == (rtl ? probe->num_glyphs : 0))
            suffix = probe;
          else
            ns_pango_glyph_string_free (probe);
        }

      if ((!repair_start || prefix) && (!repair_end || suffix))
        {
          int first = state->boundaries[left].glyph_index;
          int last = state->boundaries[right].glyph_index;

          result = ns_pango_glyph_string_new ();
          if (rtl && suffix)
            append_glyph_range (result, suffix, 0, suffix->num_glyphs,
                                state->boundaries[right].byte_offset - start);
          if (!rtl && prefix)
            append_glyph_range (result, prefix, 0, prefix_end, 0);
          append_glyph_range (result, state->glyphs, MIN (first, last), MAX (first, last), -start);
          if (rtl && prefix)
            append_glyph_range (result, prefix, prefix_end, prefix->num_glyphs, 0);
          if (!rtl && suffix)
            append_glyph_range (result, suffix, 0, suffix->num_glyphs,
                                state->boundaries[right].byte_offset - start);
          break;
        }
    }

  g_clear_pointer (&prefix, ns_pango_glyph_string_free);
  g_clear_pointer (&suffix, ns_pango_glyph_string_free);

  return result;
}

static NsPangoGlyphString *
shape_run_fragment (NsPangoLayoutLine *line,
                    ParaBreakState  *state,
                    NsPangoItem       *item)
{
  NsPangoGlyphString *glyphs = NULL;

  if (!state->disable_reuse && state->glyphs && state->can_reuse &&
      !(state->last_tab.glyphs && state->last_tab.align != NS_PANGO_TAB_LEFT))
    {
      int start = item->offset - state->glyph_offset;
      int end = start + item->length;
      int a, b;
      gboolean safe_start, safe_end;

      g_assert (start >= 0 && end <= state->glyph_length);
      ensure_glyph_boundaries (line->layout, state, item->analysis.level & 1);
      a = find_glyph_boundary (state, start);
      b = find_glyph_boundary (state, end);

      safe_start = boundary_is_safe (state, a, start);
      safe_end = boundary_is_safe (state, b, end) &&
                 !(item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN);

      if (safe_start && safe_end)
        {
          int first = state->boundaries[a].glyph_index;
          int last = state->boundaries[b].glyph_index;

          glyphs = copy_glyph_range (state->glyphs, MIN (first, last), MAX (first, last), start);
        }
      else
        glyphs = repair_run_fragment (line, state, item, a, b, !safe_start, !safe_end);
    }


  /* NS_PANGO_SHAPE_CACHE=verify shapes every reused fragment again and
   * warns when the reused glyphs differ from what shaping it gives now. The
   * reused flags may be more cautious than a fresh shaping's, never less.
   */
  if (glyphs && G_UNLIKELY (ns_pango_shape_cache_verifying ()))
    {
      NsPangoGlyphString *reference = shape_run (line, state, item);
      gboolean agree = glyphs->num_glyphs == reference->num_glyphs;

      for (int i = 0; agree && i < glyphs->num_glyphs; i++)
        {
          NsPangoGlyphInfo *a = &glyphs->glyphs[i];
          NsPangoGlyphInfo *b = &reference->glyphs[i];

          agree = a->glyph == b->glyph &&
                  glyphs->log_clusters[i] == reference->log_clusters[i] &&
                  a->geometry.width == b->geometry.width &&
                  a->geometry.x_offset == b->geometry.x_offset &&
                  a->geometry.y_offset == b->geometry.y_offset &&
                  a->attr.is_cluster_start == b->attr.is_cluster_start &&
                  a->attr.is_color == b->attr.is_color &&
                  (a->attr.unsafe_to_break || !b->attr.unsafe_to_break) &&
                  (a->attr.unsafe_to_concat || !b->attr.unsafe_to_concat);
        }

      if (!agree)
        g_warning ("glyph reuse mismatch on '%.*s'",
                   item->length, line->layout->text + item->offset);

      ns_pango_glyph_string_free (reference);
    }

  if (!glyphs)
    glyphs = shape_run (line, state, item);

  return glyphs;
}

static void
insert_run (NsPangoLayoutLine  *line,
            ParaBreakState   *state,
            NsPangoItem        *run_item,
            NsPangoGlyphString *glyphs,
            gboolean          last_run)
{
  NsPangoLayoutRun *run = g_slice_new (NsPangoLayoutRun);

  run->item = run_item;

  if (glyphs)
    run->glyphs = glyphs;
  else if (last_run && state->log_widths_offset == 0 &&
           state->glyphs &&
           !(run_item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN))
    {
      run->glyphs = steal_glyph_cache (state);
    }
  else
    run->glyphs = shape_run_fragment (line, state, run_item);

  if (last_run && state->glyphs)
    clear_glyph_cache (state);

  line->runs = g_slist_prepend (line->runs, run);
  line->length += run_item->length;

  if (state->last_tab.glyphs && run->glyphs != state->last_tab.glyphs)
    {
      gboolean found_decimal = FALSE;
      int width;

      /* Adjust the tab position so placing further runs will continue to
       * maintain the tab placement. In the case of decimal tabs, we are
       * done once we've placed the run with the decimal point.
       */

      if (state->last_tab.align == NS_PANGO_TAB_RIGHT)
        state->last_tab.width += ns_pango_glyph_string_get_width (run->glyphs);
      else if (state->last_tab.align == NS_PANGO_TAB_CENTER)
        state->last_tab.width += ns_pango_glyph_string_get_width (run->glyphs) / 2;
      else if (state->last_tab.align == NS_PANGO_TAB_DECIMAL)
        {
          int width;

          get_decimal_prefix_width (run->item, run->glyphs, line->layout->text, state->last_tab.decimal, &width, &found_decimal);

          state->last_tab.width += width;
        }

      width = MAX (state->last_tab.pos - state->last_tab.width, 0);
      state->last_tab.glyphs->glyphs[0].geometry.width = width;

      if (found_decimal || width == 0)
        state->last_tab.glyphs = NULL;
    }
}

static gboolean
break_needs_hyphen (NsPangoLayout    *layout,
                    ParaBreakState *state,
                    int             pos)
{
  return layout->log_attrs[state->start_offset + pos].break_inserts_hyphen ||
         layout->log_attrs[state->start_offset + pos].break_removes_preceding;
}

static int
find_hyphen_width (NsPangoItem *item)
{
  hb_font_t *hb_font;
  hb_codepoint_t glyph;
  const char *text = ns_pango_analysis_get_hyphen_text (&item->analysis);

  if (!item->analysis.font)
    return 0;

  /* This is not technically correct, since
   * a) we may end up inserting a different hyphen
   * b) we should reshape the entire run
   * But it is close enough in practice
   */
  hb_font = ns_pango_font_get_hb_font (item->analysis.font);
  if (text)
    {
      int width = 0;

      for (; *text; text = g_utf8_next_char (text))
        if (hb_font_get_nominal_glyph (hb_font, g_utf8_get_char (text), &glyph))
          width += hb_font_get_glyph_h_advance (hb_font, glyph);
      return width;
    }
  if (hb_font_get_nominal_glyph (hb_font, 0x2010, &glyph) ||
      hb_font_get_nominal_glyph (hb_font, '-', &glyph))
    return hb_font_get_glyph_h_advance (hb_font, glyph);

  return 0;
}

static inline void
ensure_hyphen_width (ParaBreakState *state)
{
  if (state->hyphen_width < 0)
    {
      NsPangoItem *item = state->items->data;
      state->hyphen_width = find_hyphen_width (item);
    }
}

static int
find_break_extra_width (NsPangoLayout    *layout,
                        ParaBreakState *state,
                        int             pos)
{
  /* Check whether to insert a hyphen,
   * or whether we are breaking after one of those
   * characters that turn into a hyphen,
   * or after a space.
  */
  if (layout->log_attrs[state->start_offset + pos].break_inserts_hyphen)
    {
      ensure_hyphen_width (state);

      if (layout->log_attrs[state->start_offset + pos].break_removes_preceding && pos > 0)
        return state->hyphen_width - state->log_widths[state->log_widths_offset + pos - 1];
      else
        return state->hyphen_width;
    }
  else if (pos > 0 &&
           layout->log_attrs[state->start_offset + pos - 1].is_white)
    {
      return - state->log_widths[state->log_widths_offset + pos - 1];
    }

  return 0;
}

#if 0
# define DEBUG debug
static void
debug (const char *where, NsPangoLayoutLine *line, ParaBreakState *state)
{
  int line_width = ns_pango_layout_line_get_width (line);

  g_debug ("rem %d + line %d = %d               %s",
           state->remaining_width,
           line_width,
           state->remaining_width + line_width,
           where);
}
# define DEBUG1(...) g_debug (__VA_ARGS__)
#else
# define DEBUG(where, line, state) do { } while (0)
# define DEBUG1(...) do { } while (0)
#endif

static inline void
compute_log_widths (NsPangoLayout    *layout,
                    ParaBreakState *state)
{
  NsPangoItem *item = state->items->data;
  NsPangoGlyphItem glyph_item = { item, state->glyphs };

  if (item->num_chars > state->num_log_widths)
    {
      state->log_widths = g_renew (int, state->log_widths, item->num_chars);
      state->num_log_widths = item->num_chars;
    }

  ns_pango_glyph_item_get_logical_widths (&glyph_item, layout->text, state->log_widths);
}

/* If last_tab is set, we've added a tab and remaining_width has been updated to
 * account for its origin width, which is last_tab_pos - last_tab_width. shape_run
 * updates the tab width, so we need to consider the delta when comparing
 * against remaining_width.
 */
static int
tab_width_change (ParaBreakState *state)
{
  if (state->last_tab.glyphs)
    return state->last_tab.glyphs->glyphs[0].geometry.width - (state->last_tab.pos - state->last_tab.width);

  return 0;
}

/* Tries to insert as much as possible of the item at the head of
 * state->items onto @line. Five results are possible:
 *
 *  %BREAK_NONE_FIT: Couldn't fit anything.
 *  %BREAK_SOME_FIT: The item was broken in the middle.
 *  %BREAK_ALL_FIT: Everything fit.
 *  %BREAK_EMPTY_FIT: Nothing fit, but that was ok, as we can break at the first char.
 *  %BREAK_LINE_SEPARATOR: Item begins with a line separator.
 *
 * If @force_fit is %TRUE, then %BREAK_NONE_FIT will never
 * be returned, a run will be added even if inserting the minimum amount
 * will cause the line to overflow. This is used at the start of a line
 * and until we've found at least some place to break.
 *
 * If @no_break_at_end is %TRUE, then %BREAK_ALL_FIT will never be
 * returned even when everything fits; the run will be broken earlier,
 * or %BREAK_NONE_FIT returned. This is used when the end of the
 * run is not a break position.
 *
 * Note that sometimes, %BREAK_ALL_FIT and %BREAK_NONE_FIT are the only
 * possible return values (e.g. for single-glyph runs). In such cases,
 * if both @force_fit and @no_break_at_end are true, %BREAK_ALL_FIT
 * is returned.
 *
 * This function is the core of our line-breaking, and it is long and involved.
 * Here is an outline of the algorithm, without all the bookkeeping:
 *
 * if item appears to fit entirely
 *   measure it
 *   if it actually fits
 *     return BREAK_ALL_FIT
 *
 * retry_break:
 *   for each position p in the item
 *     if adding more is 'obviously' not going to help and we have a breakpoint
 *       exit the loop
 *     if p is a possible break position
 *       if p is 'obviously' going to fit
 *         bc = p
 *       else
 *         measure breaking at p (taking extra break width into account
 *         if we don't have a break candidate yet
 *           bc = p
 *         else
 *           if p is better than bc
 *             bc = p
 *
 *   if bc does not fit and we can loosen break conditions
 *     loosen break conditions and retry break
 *
 * return bc
 */
static BreakResult
process_item (NsPangoLayout     *layout,
              NsPangoLayoutLine *line,
              ParaBreakState  *state,
              gboolean         force_fit,
              gboolean         no_break_at_end,
              gboolean         is_last_item)
{
  NsPangoItem *item = state->items->data;
  gboolean shape_set = FALSE;
  gint64 width;
  int extra_width;
  int orig_extra_width;
  int length;
  int i;
  int processing_new_item;
  int num_chars;
  gint64 orig_width;
  NsPangoWrapMode wrap;
  int break_num_chars;
  gint64 break_width;
  int break_extra_width;
  NsPangoGlyphString *break_glyphs;
  NsPangoFontMetrics *metrics;
  int safe_distance;

  DEBUG1 ("process item '%.*s'. Remaining width %d",
          item->length, layout->text + item->offset,
          state->remaining_width);

  /* We don't want to shape more than necessary, so we keep the results
   * of shaping a new item in state->glyphs, state->log_widths. Once
   * we break off initial parts of the item, we update state->log_widths_offset
   * to take that into account. Note that the widths we calculate from the
   * log_widths are an approximation, because a) log_widths are just
   * evenly divided for clusters, and b) clusters may change as we
   * break in the middle (think ff- i).
   *
   * We use state->log_widths_offset != 0 to detect if we are dealing
   * with the original item, or one that has been chopped off.
   */
  if (!state->glyphs)
    {
      ns_pango_layout_get_item_properties (item, &state->properties);
      state->has_emphasis |= state->properties.emphasis_room != 0;
      state->glyph_offset = item->offset;
      state->glyph_start_offset = state->start_offset;
      state->glyph_length = item->length;
      state->glyph_num_chars = item->num_chars;
      state->can_reuse = can_reuse_glyphs (layout, state, item);
      state->glyphs = shape_run (line, state, item);
      state->log_widths_offset = 0;
      state->item_width = 0;
      for (i = 0; i < state->glyphs->num_glyphs; i++)
        state->item_width += state->glyphs->glyphs[i].geometry.width;
      processing_new_item = TRUE;
    }
  else
    processing_new_item = FALSE;

  /* Only one character has type G_UNICODE_LINE_SEPARATOR in Unicode 5.0;
   * update this if that changes.
   */
#define LINE_SEPARATOR 0x2028

  if (!layout->single_paragraph &&
      g_utf8_get_char (layout->text + item->offset) == LINE_SEPARATOR &&
      !should_ellipsize_current_line (layout, state))
    {
      insert_run (line, state, item, NULL, TRUE);
      state->log_widths_offset += item->num_chars;

      return BREAK_LINE_SEPARATOR;
    }

  if (state->remaining_width < 0 && !no_break_at_end)  /* Wrapping off */
    {
      insert_run (line, state, item, NULL, TRUE);
      DEBUG1 ("no wrapping, all-fit");
      return BREAK_ALL_FIT;
    }

  /* Keep the width of the unconsumed text instead of summing its logical
   * widths again for every wrapped line. Large items can exceed the range
   * of a Pango unit even when each resulting line fits comfortably in it.
   */
  width = state->item_width;

  if (layout->text[item->offset] == '\t')
    {
      insert_run (line, state, item, NULL, TRUE);
      state->remaining_width -= width;
      state->remaining_width = MAX (state->remaining_width, 0);

      DEBUG1 ("tab run, all-fit");
      return BREAK_ALL_FIT;
    }

  wrap = layout->wrap;

  if (!no_break_at_end &&
      can_break_at (layout, state->start_offset + item->num_chars, wrap))
    {
      if (processing_new_item)
        {
          compute_log_widths (layout, state);
          processing_new_item = FALSE;
        }

      if (!is_last_item)
        extra_width = find_break_extra_width (layout, state, item->num_chars);
      else
        extra_width = 0;
    }
  else
    extra_width = 0;

  if ((width + extra_width <= state->remaining_width || (item->num_chars == 1 && !line->runs) ||
      (state->last_tab.glyphs && state->last_tab.align != NS_PANGO_TAB_LEFT)) &&
      !no_break_at_end)
    {
      NsPangoGlyphString *glyphs;

      DEBUG1 ("%" G_GINT64_FORMAT " + %d <= %d", width, extra_width, state->remaining_width);
      /* The original item has already been shaped above. Only a suffix
       * left over from wrapping needs to be shaped again.
       */
      if (state->log_widths_offset == 0)
        glyphs = state->glyphs;
      else
        glyphs = shape_run_fragment (line, state, item);

      width = ns_pango_glyph_string_get_width (glyphs) + tab_width_change (state);

      if (width + extra_width <= state->remaining_width || (item->num_chars == 1 && !line->runs))
        {
          if (glyphs == state->glyphs)
            glyphs = steal_glyph_cache (state);

          insert_run (line, state, item, glyphs, TRUE);

          state->remaining_width -= width;
          state->remaining_width = MAX (state->remaining_width, 0);

          DEBUG1 ("early accept '%.*s', all-fit, remaining %d",
                  item->length, layout->text + item->offset,
                  state->remaining_width);
          return BREAK_ALL_FIT;
        }

      /* if it doesn't fit after shaping, discard and proceed to break the item */
      if (glyphs != state->glyphs)
        ns_pango_glyph_string_free (glyphs);
    }

  /*** From here on, we look for a way to break item ***/

  orig_width = width;
  orig_extra_width = extra_width;
  break_width = width;
  break_extra_width = extra_width;
  break_num_chars = item->num_chars;
  wrap = layout->wrap;
  break_glyphs = NULL;

  /* Add some safety margin here. If we are farther away from the end of the
   * line than this, we don't look carefully at a break possibility.
   */
  metrics = ns_pango_font_get_metrics (item->analysis.font, item->analysis.language);
  safe_distance = ns_pango_font_metrics_get_approximate_char_width (metrics) * 3;
  ns_pango_font_metrics_unref (metrics);

  if (processing_new_item)
    {
      compute_log_widths (layout, state);
      processing_new_item = FALSE;
    }

retry_break:

  for (num_chars = 0, width = 0; num_chars < (no_break_at_end ? item->num_chars : (item->num_chars + 1)); num_chars++)
    {
      if (!is_last_item || num_chars != item->num_chars)
        extra_width = find_break_extra_width (layout, state, num_chars);
      else
        extra_width = 0;

      /* We don't want to walk the entire item if we can help it, but
       * we need to keep going at least until we've found a breakpoint
       * that 'works' (as in, it doesn't overflow the budget we have,
       * or there is no hope of finding a better one).
       *
       * We rely on the fact that MIN(width + extra_width, width) is
       * monotonically increasing.
       */

      if (MIN (width + extra_width, width) > state->remaining_width + safe_distance &&
          break_num_chars < item->num_chars)
        {
          DEBUG1 ("at %d, MIN(%" G_GINT64_FORMAT ", %" G_GINT64_FORMAT " + %d) > %d + MARGIN, breaking at %d",
                  num_chars, width, extra_width, width, state->remaining_width, break_num_chars);
          break;
        }

      /* If there are no previous runs we have to take care to grab at least one char. */
      if (can_break_at (layout, state->start_offset + num_chars, wrap) &&
          (num_chars > 0 || line->runs))
        {
          DEBUG1 ("possible breakpoint: %d, extra_width %d", num_chars, extra_width);
          if (num_chars == 0 ||
              width + extra_width < state->remaining_width - safe_distance)
            {
              DEBUG1 ("trivial accept");
              break_num_chars = num_chars;
              break_width = width;
              break_extra_width = extra_width;
            }
          else
            {
              int length;
              int new_break_width;
              NsPangoItem *new_item;
              NsPangoGlyphString *glyphs;

              length = g_utf8_offset_to_pointer (layout->text + item->offset, num_chars) - (layout->text + item->offset);

              if (num_chars < item->num_chars)
                {
                  new_item = ns_pango_item_split (item, length, num_chars);

                  if (break_needs_hyphen (layout, state, num_chars))
                    new_item->analysis.flags |= NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN;
                  else
                    new_item->analysis.flags &= ~NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN;
                }
              else
                new_item = item;

              glyphs = shape_run_fragment (line, state, new_item);

              new_break_width = ns_pango_glyph_string_get_width (glyphs) + tab_width_change (state);

              if (num_chars > 0 &&
                  (item != new_item || !is_last_item) && /* We don't collapse space at the very end */
                  layout->log_attrs[state->start_offset + num_chars - 1].is_white)
                extra_width = - state->log_widths[state->log_widths_offset + num_chars - 1];
              else if (item == new_item && !is_last_item &&
                       break_needs_hyphen (layout, state, num_chars))
                extra_width = state->hyphen_width;
              else
                extra_width = 0;

              DEBUG1 ("measured breakpoint %d: %d, extra %d", num_chars, new_break_width, extra_width);

              if (new_item != item)
                {
                  ns_pango_item_free (new_item);
                  ns_pango_item_unsplit (item, length, num_chars);
                }

              if (break_num_chars == item->num_chars ||
                  new_break_width + extra_width <= state->remaining_width ||
                  new_break_width + extra_width < break_width + break_extra_width)
                {
                  DEBUG1 ("accept breakpoint %d: %d + %d <= %" G_GINT64_FORMAT " + %d",
                          num_chars, new_break_width, extra_width, break_width, break_extra_width);
                  DEBUG1 ("replace bp %d by %d", break_num_chars, num_chars);
                  break_num_chars = num_chars;
                  break_width = new_break_width;
                  break_extra_width = extra_width;

                  if (break_glyphs)
                    ns_pango_glyph_string_free (break_glyphs);
                  break_glyphs = glyphs;
                }
              else
                {
                  DEBUG1 ("ignore breakpoint %d", num_chars);
                  ns_pango_glyph_string_free (glyphs);
                }
            }
        }

      DEBUG1 ("bp now %d", break_num_chars);
      if (num_chars < item->num_chars)
        width += state->log_widths[state->log_widths_offset + num_chars];
    }

   if (wrap == NS_PANGO_WRAP_WORD_CHAR && force_fit && break_width + break_extra_width > state->remaining_width)
    {
      /* Try again, with looser conditions */
      DEBUG1 ("does not fit, try again with wrap-char");
      wrap = NS_PANGO_WRAP_CHAR;
      break_num_chars = item->num_chars;
      break_width = orig_width;
      break_extra_width = orig_extra_width;
      g_clear_pointer (&break_glyphs, ns_pango_glyph_string_free);
      goto retry_break;
    }

  if (force_fit || break_width + break_extra_width <= state->remaining_width)       /* Successfully broke the item */
    {
      if (state->remaining_width >= 0)
        {
          state->remaining_width = MAX (state->remaining_width - break_width - break_extra_width, 0);
        }

      if (break_num_chars == item->num_chars)
        {
          if (can_break_at (layout, state->start_offset + break_num_chars, wrap) &&
              break_needs_hyphen (layout, state, break_num_chars))
            item->analysis.flags |= NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN;

          insert_run (line, state, item, NULL, TRUE);

          if (break_glyphs)
            ns_pango_glyph_string_free (break_glyphs);

          DEBUG1 ("all-fit '%.*s', remaining %d",
                  item->length, layout->text + item->offset,
                  state->remaining_width);
          return BREAK_ALL_FIT;
        }
      else if (break_num_chars == 0)
        {
          if (break_glyphs)
            ns_pango_glyph_string_free (break_glyphs);

          DEBUG1 ("empty-fit, remaining %d", state->remaining_width);
          return BREAK_EMPTY_FIT;
        }
      else
        {
          NsPangoItem *new_item;

          length = g_utf8_offset_to_pointer (layout->text + item->offset, break_num_chars) - (layout->text + item->offset);

          new_item = ns_pango_item_split (item, length, break_num_chars);

          insert_run (line, state, new_item, break_glyphs, FALSE);

          for (i = 0; i < break_num_chars; i++)
            state->item_width -= state->log_widths[state->log_widths_offset + i];
          state->log_widths_offset += break_num_chars;

          /* Shaped items should never be broken */
          g_assert (!shape_set);

          DEBUG1 ("some-fit '%.*s', remaining %d",
                  new_item->length, layout->text + new_item->offset,
                  state->remaining_width);
          return BREAK_SOME_FIT;
        }
    }
  else
    {
      clear_glyph_cache (state);

      if (break_glyphs)
        ns_pango_glyph_string_free (break_glyphs);

      DEBUG1 ("none-fit, remaining %d", state->remaining_width);
      return BREAK_NONE_FIT;
    }
}

/* The resolved direction for the line is always one
 * of LTR/RTL; not a week or neutral directions
 */
static void
line_set_resolved_dir (NsPangoLayoutLine *line,
                       NsPangoDirection   direction)
{
  switch (direction)
    {
    default:
    case NS_PANGO_DIRECTION_LTR:
    case NS_PANGO_DIRECTION_TTB_RTL:
    case NS_PANGO_DIRECTION_WEAK_LTR:
    case NS_PANGO_DIRECTION_NEUTRAL:
      line->resolved_dir = NS_PANGO_DIRECTION_LTR;
      break;
    case NS_PANGO_DIRECTION_RTL:
    case NS_PANGO_DIRECTION_WEAK_RTL:
    case NS_PANGO_DIRECTION_TTB_LTR:
      line->resolved_dir = NS_PANGO_DIRECTION_RTL;
      break;
    }

  /* The direction vs. gravity dance:
   *    - If gravity is SOUTH, leave direction untouched.
   *    - If gravity is NORTH, switch direction.
   *    - If gravity is EAST, set to LTR, as
   *      it's a clockwise-rotated layout, so the rotated
   *      top is unrotated left.
   *    - If gravity is WEST, set to RTL, as
   *      it's a counter-clockwise-rotated layout, so the rotated
   *      top is unrotated right.
   *
   * A similar dance is performed in pango-context.c:
   * itemize_state_add_character().  Keep in synch.
   */
  switch (ns_pango_context_get_gravity (line->layout->context))
    {
    default:
    case NS_PANGO_GRAVITY_AUTO:
    case NS_PANGO_GRAVITY_SOUTH:
      break;
    case NS_PANGO_GRAVITY_NORTH:
      line->resolved_dir = NS_PANGO_DIRECTION_LTR
                         + NS_PANGO_DIRECTION_RTL
                         - line->resolved_dir;
      break;
    case NS_PANGO_GRAVITY_EAST:
      /* This is in fact why deprecated TTB_RTL is LTR */
      line->resolved_dir = NS_PANGO_DIRECTION_LTR;
      break;
    case NS_PANGO_GRAVITY_WEST:
      /* This is in fact why deprecated TTB_LTR is RTL */
      line->resolved_dir = NS_PANGO_DIRECTION_RTL;
      break;
    }
}

static gboolean
should_ellipsize_current_line (NsPangoLayout    *layout,
                               ParaBreakState *state)
{
  if (G_LIKELY (layout->ellipsize == NS_PANGO_ELLIPSIZE_NONE || layout->width < 0))
    return FALSE;

  if (layout->wrap == NS_PANGO_WRAP_NONE)
    return TRUE;

  if (layout->height >= 0)
    {
      /* state->remaining_height is height of layout left */

      /* if we can't stuff two more lines at the current guess of line height,
       * the line we are going to produce is going to be the last line
       */
      return state->line_height * 2 > state->remaining_height;
    }
  else
    {
      /* -layout->height is number of lines per paragraph to show */
      return state->line_of_par == - layout->height;
    }
}

static void
add_line (NsPangoLayoutLine *line,
          ParaBreakState  *state)
{
  NsPangoLayout *layout = line->layout;

  /* we prepend, then reverse the list later */
  layout->lines = g_slist_prepend (layout->lines, line);
  layout->line_count++;

  if (layout->height >= 0)
    {
      NsPangoRectangle logical_rect;
      ns_pango_layout_line_get_extents (line, NULL, &logical_rect);
      state->remaining_height -= logical_rect.height;
      state->remaining_height -= layout->spacing;
      state->line_height = logical_rect.height;
    }
}

static void
process_line (NsPangoLayout    *layout,
              ParaBreakState *state)
{
  NsPangoLayoutLine *line;

  gboolean have_break = FALSE;      /* If we've seen a possible break yet */
  int break_remaining_width = 0;    /* Remaining width before adding run with break */
  int break_start_offset = 0;       /* Start offset before adding run with break */
  GSList *break_link = NULL;        /* Link holding run before break */
  gboolean wrapped = FALSE;         /* If we had to wrap the line */
  gboolean starts_left;

  line = ns_pango_layout_line_new (layout);
  line->start_index = state->line_start_index;
  line->is_paragraph_start = state->line_of_par == 1;
  line_set_resolved_dir (line, state->base_dir);
  starts_left = line->resolved_dir != NS_PANGO_DIRECTION_RTL;

  state->line_width = layout->width;
  if (state->line_width >= 0 && layout->alignment != NS_PANGO_ALIGN_CENTER)
    {
      if (line->is_paragraph_start && layout->indent >= 0)
        state->line_width -= layout->indent;
      else if (!line->is_paragraph_start && layout->indent < 0)
        state->line_width += layout->indent;

      if (state->line_width < 0)
        state->line_width = 0;
    }

  if (state->break_spaces && state->line_width >= 0)
    state->line_width = MAX (state->line_width -
                             break_space_at (state->break_spaces, line->start_index, starts_left), 0);

  if (G_UNLIKELY (should_ellipsize_current_line (layout, state)))
    state->remaining_width = -1;
  else
    state->remaining_width = state->line_width;

  state->last_tab.glyphs = NULL;
  state->last_tab.index = 0;
  state->last_tab.align = NS_PANGO_TAB_LEFT;

  DEBUG ("starting to fill line", line, state);

  while (state->items)
    {
      NsPangoItem *item = state->items->data;
      BreakResult result;
      int old_num_chars;
      int old_remaining_width;
      gboolean first_item_in_line;
      gboolean last_item_in_line;

      old_num_chars = item->num_chars;
      old_remaining_width = state->remaining_width;
      first_item_in_line = line->runs == NULL;
      last_item_in_line = state->items->next == NULL && !state->continues;

      result = process_item (layout, line, state, !have_break, FALSE, last_item_in_line);

      switch (result)
        {
        case BREAK_ALL_FIT:
          if (layout->text[item->offset] != '\t' &&
              can_break_in (layout, state->start_offset, old_num_chars, !first_item_in_line))
            {
              have_break = TRUE;
              break_remaining_width = old_remaining_width;
              break_start_offset = state->start_offset;
              break_link = line->runs->next;
              DEBUG1 ("all-fit, have break");
            }

          state->items = g_list_delete_link (state->items, state->items);
          state->start_offset += old_num_chars;

          break;

        case BREAK_EMPTY_FIT:
          wrapped = TRUE;
          goto done;

        case BREAK_SOME_FIT:
          state->start_offset += old_num_chars - item->num_chars;
          wrapped = TRUE;
          goto done;

        case BREAK_NONE_FIT:
          /* Back up over unused runs to run where there is a break */
          while (line->runs && line->runs != break_link)
            {
              NsPangoLayoutRun *run = line->runs->data;

              /* If we uninsert the current tab run,
               * we need to reset the tab state
               */
              if (run->glyphs == state->last_tab.glyphs)
                {
                  state->last_tab.glyphs = NULL;
                  state->last_tab.index = 0;
                  state->last_tab.align = NS_PANGO_TAB_LEFT;
                }

              state->items = g_list_prepend (state->items, uninsert_run (line));
            }

          state->start_offset = break_start_offset;
          state->remaining_width = break_remaining_width;
          last_item_in_line = state->items->next == NULL && !state->continues;

          /* Reshape run to break */
          item = state->items->data;

          old_num_chars = item->num_chars;
          result = process_item (layout, line, state, TRUE, TRUE, last_item_in_line);
          switch (result)
            {
            case BREAK_ALL_FIT:
              state->items = g_list_delete_link (state->items, state->items);
              state->start_offset += old_num_chars;
              break;

            case BREAK_EMPTY_FIT:
              wrapped = TRUE;
              break;

            case BREAK_SOME_FIT:
              state->start_offset += old_num_chars - item->num_chars;
              wrapped = TRUE;
              break;

            case BREAK_NONE_FIT:
            case BREAK_LINE_SEPARATOR:
            default:
              g_assert_not_reached ();
            }
          goto done;

        case BREAK_LINE_SEPARATOR:
          state->items = g_list_delete_link (state->items, state->items);
          state->start_offset += old_num_chars;
          /* A line-separate is just a forced break.  Set wrapped, so we do justification */
          wrapped = TRUE;
          goto done;

        default:
          break;
        }
    }

 done:
  if (state->break_spaces && state->remaining_width >= 0)
    state->remaining_width = MAX (state->remaining_width -
                                  break_space_at (state->break_spaces, line->start_index + line->length, !starts_left), 0);

  wrapped |= state->continues && !state->items;
  ns_pango_layout_line_postprocess (line, state, wrapped);
  DEBUG1 ("line %d done. remaining %d", state->line_of_par, state->remaining_width);
  add_line (line, state);
  state->line_of_par++;
  state->line_start_index += line->length;
  state->line_start_offset = state->start_offset;
}

static guint8 *
get_break_glue (const char      *text,
                int              start,
                int              length,
                NsPangoAttrList *attrs,
                int              max_chars,
                int             *n_chars)
{
  guint8 *glue = NULL;
  const char *p = text + start;
  int pos = 0;

  if (!attrs || !attrs->attributes)
    return NULL;

  for (guint i = 0; i < attrs->attributes->len; i++)
    {
      const NsPangoAttribute *attr = g_ptr_array_index (attrs->attributes, i);

      if (attr->start_index >= (guint) (start + length))
        break;
      if (attr->klass->type != NS_PANGO_ATTR_BREAK_GLUE ||
          attr->start_index < (guint) start)
        continue;

      if (!glue)
        {
          *n_chars = MIN (ns_pango_utf8_strlen (text + start, length), max_chars);
          glue = g_new0 (guint8, *n_chars + 1);
        }
      for (; p < text + attr->start_index; p = g_utf8_next_char (p))
        pos++;
      if (p != text + attr->start_index || pos >= *n_chars)
        continue;
      glue[pos] = ((const NsPangoAttrInt *) attr)->value;
    }

  return glue;
}

static void
move_breaks (NsPangoLogAttr *from,
             NsPangoLogAttr *to)
{
  to->is_line_break = from->is_line_break;
  to->is_mandatory_break = from->is_mandatory_break;
  to->is_char_break = from->is_char_break;
  to->break_inserts_hyphen = from->break_inserts_hyphen;
  to->break_removes_preceding = from->break_removes_preceding;
  from->is_line_break = FALSE;
  from->is_mandatory_break = FALSE;
  from->is_char_break = FALSE;
  from->break_inserts_hyphen = FALSE;
  from->break_removes_preceding = FALSE;
}

static void
break_around_glue (const char     *text,
                   int             length,
                   const guint8   *glue,
                   int             n_chars,
                   NsPangoLogAttr *log_attrs)
{
  GString *plain = g_string_sized_new (length);
  NsPangoLogAttr *plain_attrs;
  const char *p = text;
  int n_plain = 0;
  int glue_start = -1;

  for (int i = 0; i < n_chars; i++, p = g_utf8_next_char (p))
    if (!glue[i])
      {
        g_string_append_len (plain, p, g_utf8_next_char (p) - p);
        n_plain++;
      }

  plain_attrs = g_new0 (NsPangoLogAttr, n_plain + 1);
  plain_attrs[0] = log_attrs[0];
  ns_pango_default_break (plain->str, plain->len, NULL, plain_attrs, n_plain + 1);

  for (int i = 0, k = 0; i <= n_chars; i++)
    {
      if (i < n_chars && glue[i])
        {
          memset (&log_attrs[i], 0, sizeof log_attrs[i]);
          log_attrs[i].is_cursor_position = TRUE;
          if (glue_start < 0 && glue[i] == NS_PANGO_GLUE_NEXT)
            glue_start = i;
          continue;
        }
      log_attrs[i] = plain_attrs[k++];
      if (glue_start >= 0 && i < n_chars)
        move_breaks (&log_attrs[i], &log_attrs[glue_start]);
      else if (glue_start > 0)
        log_attrs[glue_start].is_line_break = log_attrs[glue_start].is_char_break =
          log_attrs[glue_start - 1].is_white;
      glue_start = -1;
    }

  g_free (plain_attrs);
  g_string_free (plain, TRUE);
}

static void
get_items_log_attrs (const char    *text,
                     int            start,
                     int            length,
                     GList         *items,
                     NsPangoAttrList *glue_attrs,
                     NsPangoAttrList *attrs,
                     NsPangoLogAttr  *log_attrs,
                     int            log_attrs_len)
{
  int offset = 0;
  GList *l;
  int n_chars = 0;
  guint8 *glue = get_break_glue (text, start, length, glue_attrs, log_attrs_len - 1, &n_chars);

  if (glue)
    break_around_glue (text + start, length, glue, n_chars, log_attrs);
  else
    ns_pango_default_break (text + start, length, NULL, log_attrs, log_attrs_len);
  g_free (glue);

  for (l = items; l; l = l->next)
    {
      NsPangoItem *item = l->data;
      g_assert (item->offset <= start + length);
      g_assert (item->length <= (start + length) - item->offset);

      ns_pango_tailor_break (text + item->offset,
                          item->length,
                          &item->analysis,
                          -1,
                          log_attrs + offset,
                          item->num_chars + 1);

      offset += item->num_chars;
    }

  if (attrs && items)
    {
      NsPangoItem *item = items->data;
      ns_pango_attr_break (text + start, length, attrs, item->offset, log_attrs, log_attrs_len);
    }
}

static NsPangoAttrList *
ns_pango_layout_get_effective_attributes (NsPangoLayout *layout)
{
  NsPangoAttrList *attrs;

  if (layout->attrs)
    attrs = ns_pango_attr_list_copy (layout->attrs);
  else
    attrs = NULL;

  if (layout->font_desc)
    {
      NsPangoAttribute *attr = ns_pango_attr_font_desc_new (layout->font_desc);

      if (!attrs)
        attrs = ns_pango_attr_list_new ();

      ns_pango_attr_list_insert_before (attrs, attr);
    }

  if (layout->single_paragraph)
    {
      NsPangoAttribute *attr = ns_pango_attr_show_new (NS_PANGO_SHOW_LINE_BREAKS);

      if (!attrs)
        attrs = ns_pango_attr_list_new ();

      ns_pango_attr_list_insert_before (attrs, attr);
    }

  return attrs;
}

static gboolean
affects_itemization (NsPangoAttribute *attr,
                     gpointer        data)
{
  switch ((int)attr->klass->type)
    {
    /* These affect font selection */
    case NS_PANGO_ATTR_LANGUAGE:
    case NS_PANGO_ATTR_FAMILY:
    case NS_PANGO_ATTR_STYLE:
    case NS_PANGO_ATTR_WEIGHT:
    case NS_PANGO_ATTR_VARIANT:
    case NS_PANGO_ATTR_STRETCH:
    case NS_PANGO_ATTR_WIDTH:
    case NS_PANGO_ATTR_SIZE:
    case NS_PANGO_ATTR_FONT_DESC:
    case NS_PANGO_ATTR_SCALE:
    case NS_PANGO_ATTR_FALLBACK:
    case NS_PANGO_ATTR_ABSOLUTE_SIZE:
    case NS_PANGO_ATTR_GRAVITY:
    case NS_PANGO_ATTR_GRAVITY_HINT:
    case NS_PANGO_ATTR_FONT_SCALE:
    /* These need to be constant across runs */
    case NS_PANGO_ATTR_LETTER_SPACING:
    case NS_PANGO_ATTR_WORD_SPACING:
    case NS_PANGO_ATTR_HYPHEN_TEXT:
    case NS_PANGO_ATTR_EMPHASIS_ROOM:
    case NS_PANGO_ATTR_SHAPE:
    case NS_PANGO_ATTR_RISE:
    case NS_PANGO_ATTR_BASELINE_SHIFT:
    case NS_PANGO_ATTR_LINE_HEIGHT:
    case NS_PANGO_ATTR_ABSOLUTE_LINE_HEIGHT:
    case NS_PANGO_ATTR_TEXT_TRANSFORM:
      return TRUE;
    default:
      return FALSE;
    }
}

static gboolean
affects_break_or_shape (NsPangoAttribute *attr,
                        gpointer        data)
{
  switch ((int)attr->klass->type)
    {
    /* Affects breaks */
    case NS_PANGO_ATTR_ALLOW_BREAKS:
    case NS_PANGO_ATTR_LINE_BREAK:
    case NS_PANGO_ATTR_WORD:
    case NS_PANGO_ATTR_SENTENCE:
    /* Affects shaping */
    case NS_PANGO_ATTR_INSERT_HYPHENS:
    case NS_PANGO_ATTR_FONT_FEATURES:
    case NS_PANGO_ATTR_SHOW:
      return TRUE;
    default:
      return FALSE;
    }
}

static gboolean
is_break_glue (NsPangoAttribute *attr,
               gpointer          data)
{
  return attr->klass->type == NS_PANGO_ATTR_BREAK_GLUE;
}

static gboolean
is_break_space (NsPangoAttribute *attr,
                gpointer          data)
{
  (void) data;
  return attr->klass->type == NS_PANGO_ATTR_BREAK_SPACE_LEFT ||
         attr->klass->type == NS_PANGO_ATTR_BREAK_SPACE_RIGHT;
}

static NsPangoLayoutRun *
break_space_run_new (const NsPangoLayoutLine *line,
                     int                      index,
                     int                      space)
{
  NsPangoRectangle rect = { 0, 0, space, 0 };
  NsPangoLayoutRun *run = g_slice_new0 (NsPangoLayoutRun);

  run->item = ns_pango_item_new ();
  run->item->offset = index;
  if (line->runs)
    {
      const NsPangoLayoutRun *neighbor = line->runs->data;

      if (neighbor->item->analysis.font)
        run->item->analysis.font = g_object_ref (neighbor->item->analysis.font);
      run->item->analysis.language = neighbor->item->analysis.language;
    }
  run->item->analysis.extra_attrs = g_slist_prepend (NULL, ns_pango_attr_shape_new (&rect, &rect));

  run->glyphs = ns_pango_glyph_string_new ();
  ns_pango_glyph_string_set_size (run->glyphs, 1);
  memset (&run->glyphs->glyphs[0], 0, sizeof run->glyphs->glyphs[0]);
  run->glyphs->glyphs[0].glyph = NS_PANGO_GLYPH_EMPTY;
  run->glyphs->glyphs[0].geometry.width = space;
  run->glyphs->glyphs[0].attr.is_cluster_start = 1;
  run->glyphs->log_clusters[0] = 0;

  return run;
}

static void
add_break_space_runs (NsPangoLayout         *layout,
                      const NsPangoAttrList *break_spaces)
{
  for (GSList *l = layout->lines; l; l = l->next)
    {
      NsPangoLayoutLine *line = l->data;
      int line_end = line->start_index + line->length;
      gboolean starts_left = line->resolved_dir != NS_PANGO_DIRECTION_RTL;
      int left = break_space_at (break_spaces, starts_left ? line->start_index : line_end, TRUE);
      int right = break_space_at (break_spaces, starts_left ? line_end : line->start_index, FALSE);

      if (left > 0)
        line->runs = g_slist_prepend (line->runs,
                                      break_space_run_new (line, line->start_index, left));
      if (right > 0)
        line->runs = g_slist_append (line->runs,
                                     break_space_run_new (line, line_end, right));
      if (left > 0 || right > 0)
        ((NsPangoLayoutLinePrivate *) line)->cache_status = NOT_CACHED;
    }
}

static void
apply_attributes_to_items (GList         *items,
                           NsPangoAttrList *attrs)
{
  GList *l;
  NsPangoAttrIterator iter;

  if (!attrs)
    return;

  _ns_pango_attr_list_get_iterator (attrs, &iter);

  for (l = items; l; l = l->next)
    {
      NsPangoItem *item = l->data;
      ns_pango_item_apply_attrs (item, &iter);
    }

  _ns_pango_attr_iterator_destroy (&iter);
}

static int
compare_run_offset (gconstpointer a,
                    gconstpointer b)
{
  const GSList *a_link = *(GSList * const *)a;
  const GSList *b_link = *(GSList * const *)b;
  const NsPangoGlyphItem *a_run = a_link->data;
  const NsPangoGlyphItem *b_run = b_link->data;

  return (a_run->item->offset > b_run->item->offset) -
         (a_run->item->offset < b_run->item->offset);
}

static void
apply_attributes_to_runs (NsPangoLayout   *layout,
                          NsPangoAttrList *attrs)
{
  NsPangoAttrIterator iter;
  GPtrArray *runs;
  GSList *ll;

  if (!attrs || !_ns_pango_attr_list_has_attributes (attrs))
    return;

  runs = g_ptr_array_new ();
  for (ll = layout->lines; ll; ll = ll->next)
    {
      NsPangoLayoutLine *line = ll->data;

      for (GSList *rl = line->runs; rl; rl = rl->next)
        g_ptr_array_add (runs, rl);
    }
  g_ptr_array_sort (runs, compare_run_offset);

  _ns_pango_attr_list_get_iterator (attrs, &iter);
  for (guint i = 0; i < runs->len; i++)
    {
      GSList *link = g_ptr_array_index (runs, i);
      NsPangoGlyphItem *glyph_item = link->data;

      if ((guint) glyph_item->item->offset < iter.start_index)
        {
          _ns_pango_attr_iterator_destroy (&iter);
          _ns_pango_attr_list_get_iterator (attrs, &iter);
        }

      link->data = _ns_pango_glyph_item_apply_attrs (glyph_item, layout->text, &iter);
    }
  _ns_pango_attr_iterator_destroy (&iter);
  g_ptr_array_unref (runs);

  for (ll = layout->lines; ll; ll = ll->next)
    {
      NsPangoLayoutLine *line = ll->data;
      GSList *old_runs = line->runs;
      GSList **tail = &line->runs;

      for (GSList *rl = old_runs; rl; rl = rl->next)
        {
          *tail = rl->data;
          while (*tail)
            tail = &(*tail)->next;
        }
      *tail = NULL;
      g_slist_free (old_runs);
    }
}

typedef struct
{
  NsPangoAttrList *list;
  NsPangoAttrList  view;
  guint            next;
} AttrWindow;

static void
attr_window_init (AttrWindow      *window,
                  NsPangoAttrList *list)
{
  window->list = list;
  window->next = 0;
  _ns_pango_attr_list_init (&window->view);
}

static void
attr_window_clear (AttrWindow *window)
{
  if (window->view.attributes)
    g_ptr_array_free (window->view.attributes, TRUE);
}

static NsPangoAttrList *
attr_window_move (AttrWindow *window,
                  guint       start,
                  guint       end)
{
  GPtrArray *all = window->list ? window->list->attributes : NULL;
  GPtrArray *active = window->view.attributes;
  guint kept = 0;

  if (!all)
    return NULL;

  if (!active)
    active = window->view.attributes = g_ptr_array_new ();

  for (guint i = 0; i < active->len; i++)
    {
      NsPangoAttribute *attr = g_ptr_array_index (active, i);

      if (attr->end_index > start)
        active->pdata[kept++] = attr;
    }
  g_ptr_array_set_size (active, kept);

  for (; window->next < all->len; window->next++)
    {
      NsPangoAttribute *attr = g_ptr_array_index (all, window->next);

      if (attr->start_index >= end)
        break;
      if (attr->end_index > start)
        g_ptr_array_add (active, attr);
    }

  return active->len ? &window->view : NULL;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

static void
ns_pango_layout_check_lines (NsPangoLayout *layout)
{
  const char *start;
  gboolean done = FALSE;
  int start_offset;
  NsPangoAttrList *attrs;
  NsPangoAttrList *itemize_attrs;
  NsPangoAttrList *shape_attrs;
  NsPangoAttrList *glue_attrs = NULL;
  AttrWindow itemize_window, shape_window, glue_window;
  NsPangoDirection prev_base_dir = NS_PANGO_DIRECTION_NEUTRAL;
  NsPangoDirection base_dir = NS_PANGO_DIRECTION_NEUTRAL;
  ParaBreakState state;
  gboolean need_log_attrs;

  check_context_changed (layout);

  if (G_LIKELY (layout->lines))
    return;

  /* For simplicity, we make sure at this point that layout->text
   * is non-NULL even if it is zero length
   */
  if (G_UNLIKELY (!layout->text))
    ns_pango_layout_set_text (layout, NULL, 0);

  attrs = ns_pango_layout_get_effective_attributes (layout);
  if (attrs)
    {
      state.break_spaces = ns_pango_attr_list_filter (attrs, is_break_space, NULL);
      glue_attrs = ns_pango_attr_list_filter (attrs, is_break_glue, NULL);
      shape_attrs = ns_pango_attr_list_filter (attrs, affects_break_or_shape, NULL);
      itemize_attrs = ns_pango_attr_list_filter (attrs, affects_itemization, NULL);
    }
  else
    {
      state.break_spaces = NULL;
      shape_attrs = NULL;
      itemize_attrs = NULL;
    }

  attr_window_init (&itemize_window, itemize_attrs);
  attr_window_init (&shape_window, shape_attrs);
  attr_window_init (&glue_window, glue_attrs);

  if (!layout->log_attrs)
    {
      layout->log_attrs = g_new0 (NsPangoLogAttr, layout->n_chars + 1);
      need_log_attrs = TRUE;
    }
  else
    {
      need_log_attrs = FALSE;
    }

  start_offset = 0;
  start = layout->text;

  /* Find the first strong direction of the text */
  if (layout->auto_dir)
    {
      prev_base_dir = ns_pango_find_base_dir (layout->text, layout->length);
      if (prev_base_dir == NS_PANGO_DIRECTION_NEUTRAL)
        prev_base_dir = ns_pango_context_get_base_dir (layout->context);
    }
  else
    base_dir = ns_pango_context_get_base_dir (layout->context);

  /* these are only used if layout->height >= 0 */
  state.remaining_height = layout->height;
  state.line_height = -1;
  if (layout->height >= 0)
    {
      NsPangoRectangle logical = { 0, };
      int height = 0;
      ns_pango_layout_get_empty_extents_and_height_at_index (layout, 0, &logical, TRUE, &height);
      state.line_height = layout->line_spacing == 0.0 ? logical.height : layout->line_spacing * height;
    }

  /* NS_PANGO_SHAPE_CACHE=0 turns off every reuse of shaping results, this one
   * included, so that the output can be compared against shaping everything.
   */
  state.disable_reuse = !ns_pango_caches_enabled ();
  state.has_emphasis = FALSE;
  state.log_widths = NULL;
  state.num_log_widths = 0;
  state.baseline_shifts = NULL;

  DEBUG1 ("START layout");
  do
    {
      int delim_len;
      const char *end;
      int delimiter_index, next_para_index;
      int para_start, para_end;
      NsPangoAttrList *para_shape_attrs;

      if (layout->single_paragraph)
        {
          delimiter_index = layout->length;
          next_para_index = layout->length;
        }
      else
        {
          ns_pango_find_paragraph_boundary (start,
                                         (layout->text + layout->length) - start,
                                         &delimiter_index,
                                         &next_para_index);
        }

      g_assert (next_para_index >= delimiter_index);

      if (layout->auto_dir)
        {
          base_dir = ns_pango_find_base_dir (start, delimiter_index);

          /* Propagate the base direction for neutral paragraphs */
          if (base_dir == NS_PANGO_DIRECTION_NEUTRAL)
            base_dir = prev_base_dir;
          else
            prev_base_dir = base_dir;
        }

      end = start + delimiter_index;

      delim_len = next_para_index - delimiter_index;

      if (end == (layout->text + layout->length))
        done = TRUE;
      state.continues = done && layout->continues;

      g_assert (end <= (layout->text + layout->length));
      g_assert (start <= (layout->text + layout->length));
      g_assert (delim_len < 4); /* PS is 3 bytes */
      g_assert (delim_len >= 0);

      para_start = start - layout->text;
      para_end = para_start + next_para_index;
      para_shape_attrs = attr_window_move (&shape_window, para_start, para_end);

      state.attrs = itemize_attrs;
      state.items = ns_pango_itemize_with_font (layout->context,
                                             base_dir,
                                             layout->text,
                                             para_start,
                                             start_offset,
                                             end - start,
                                             attr_window_move (&itemize_window, para_start, para_end),
                                             NULL,
                                             NULL);

      apply_attributes_to_items (state.items, para_shape_attrs);

      if (need_log_attrs)
        get_items_log_attrs (layout->text,
                             start - layout->text,
                             delimiter_index + delim_len,
                             state.items,
                             attr_window_move (&glue_window, para_start, para_end),
                             para_shape_attrs,
                             layout->log_attrs + start_offset,
                             layout->n_chars + 1 - start_offset);

      state.items = ns_pango_itemize_post_process_items (layout->context,
                                                      layout->text,
                                                      layout->log_attrs,
                                                      state.items);

      state.base_dir = base_dir;
      state.line_of_par = 1;
      state.start_offset = start_offset;
      state.line_start_offset = start_offset;
      state.line_start_index = start - layout->text;

      state.glyphs = NULL;
      state.boundaries = NULL;
      state.n_boundaries = 0;

      /* for deterministic bug hunting's sake set everything! */
      state.line_width = -1;
      state.remaining_width = -1;
      state.log_widths_offset = 0;

      state.hyphen_width = -1;

      if (state.items)
        {
          while (state.items)
            process_line (layout, &state);
        }
      else
        {
          NsPangoLayoutLine *empty_line;

          empty_line = ns_pango_layout_line_new (layout);
          empty_line->start_index = state.line_start_index;
          empty_line->is_paragraph_start = TRUE;
          line_set_resolved_dir (empty_line, base_dir);

          add_line (empty_line, &state);
        }

      clear_glyph_cache (&state);

      if (layout->height >= 0 && state.remaining_height < state.line_height)
        done = TRUE;

      if (!done)
        start_offset += ns_pango_utf8_strlen (start, (end - start) + delim_len);

      start = end + delim_len;
      if (layout->continues && start == layout->text + layout->length)
        done = TRUE;
    }
  while (!done);

  g_free (state.log_widths);
  g_list_free_full (state.baseline_shifts, g_free);

  apply_attributes_to_runs (layout, attrs);
  if (state.break_spaces)
    {
      add_break_space_runs (layout, state.break_spaces);
      ns_pango_attr_list_unref (state.break_spaces);
    }
  layout->lines = g_slist_reverse (layout->lines);
  if (state.has_emphasis)
    ns_pango_layout_add_emphasis_room (layout);

  attr_window_clear (&itemize_window);
  attr_window_clear (&shape_window);
  attr_window_clear (&glue_window);

  ns_pango_attr_list_unref (itemize_attrs);
  ns_pango_attr_list_unref (glue_attrs);
  ns_pango_attr_list_unref (shape_attrs);
  ns_pango_attr_list_unref (attrs);

  int w, h;
  ns_pango_layout_get_size (layout, &w, &h);
  DEBUG1 ("DONE %d %d", w, h);
}

#pragma GCC diagnostic pop

/**
 * ns_pango_layout_line_ref:
 * @line: (nullable): a `NsPangoLayoutLine`
 *
 * Increase the reference count of a `NsPangoLayoutLine` by one.
 *
 * Returns: (transfer full) (nullable): the line passed in.
 *
 * Since: 1.10
 */
NsPangoLayoutLine *
ns_pango_layout_line_ref (NsPangoLayoutLine *line)
{
  NsPangoLayoutLinePrivate *private = (NsPangoLayoutLinePrivate *)line;

  if (line == NULL)
    return NULL;

  g_atomic_int_inc ((int *) &private->ref_count);

  return line;
}

/**
 * ns_pango_layout_line_unref:
 * @line: a `NsPangoLayoutLine`
 *
 * Decrease the reference count of a `NsPangoLayoutLine` by one.
 *
 * If the result is zero, the line and all associated memory
 * will be freed.
 */
void
ns_pango_layout_line_unref (NsPangoLayoutLine *line)
{
  NsPangoLayoutLinePrivate *private = (NsPangoLayoutLinePrivate *)line;

  if (line == NULL)
    return;

  g_return_if_fail (private->ref_count > 0);

  if (g_atomic_int_dec_and_test ((int *) &private->ref_count))
    {
      g_slist_foreach (line->runs, (GFunc)free_run, GINT_TO_POINTER (1));
      g_slist_free (line->runs);
      g_slice_free (NsPangoLayoutLinePrivate, private);
    }
}

/**
 * ns_pango_layout_line_x_to_index:
 * @line: a `NsPangoLayoutLine`
 * @x_pos: the X offset (in Pango units) from the left edge of the line.
 * @index_: (out): location to store calculated byte index for the grapheme
 *   in which the user clicked
 * @trailing: (out): location to store an integer indicating where in the
 *   grapheme the user clicked. It will either be zero, or the number of
 *   characters in the grapheme. 0 represents the leading edge of the grapheme.
 *
 * Converts from x offset to the byte index of the corresponding character
 * within the text of the layout.
 *
 * If @x_pos is outside the line, @index_ and @trailing will point to the very
 * first or very last position in the line. This determination is based on the
 * resolved direction of the paragraph; for example, if the resolved direction
 * is right-to-left, then an X position to the right of the line (after it)
 * results in 0 being stored in @index_ and @trailing. An X position to the
 * left of the line results in @index_ pointing to the (logical) last grapheme
 * in the line and @trailing being set to the number of characters in that
 * grapheme. The reverse is true for a left-to-right line.
 *
 * Returns: %FALSE if @x_pos was outside the line, %TRUE if inside
 */
gboolean
ns_pango_layout_line_x_to_index (NsPangoLayoutLine *line,
                              int              x_pos,
                              int             *index,
                              int             *trailing)
{
  GSList *tmp_list;
  gint start_pos = 0;
  gint first_index = 0; /* line->start_index */
  gint first_offset;
  gint last_index;      /* start of last grapheme in line */
  gint last_offset;
  gint end_index;       /* end iterator for line */
  gint end_offset;      /* end iterator for line */
  NsPangoLayout *layout;
  gint last_trailing;
  gboolean suppress_last_trailing;

  g_return_val_if_fail (LINE_IS_VALID (line), FALSE);

  layout = line->layout;

  /* Find the last index in the line
   */
  first_index = line->start_index;

  if (line->length == 0)
    {
      if (index)
        *index = first_index;
      if (trailing)
        *trailing = 0;

      return FALSE;
    }

  g_assert (line->length > 0);

  first_offset = g_utf8_pointer_to_offset (layout->text, layout->text + line->start_index);

  end_index = first_index + line->length;
  end_offset = first_offset + g_utf8_pointer_to_offset (layout->text + first_index, layout->text + end_index);

  last_index = end_index;
  last_offset = end_offset;
  last_trailing = 0;
  do
    {
      last_index = g_utf8_prev_char (layout->text + last_index) - layout->text;
      last_offset--;
      last_trailing++;
    }
  while (last_offset > first_offset && !layout->log_attrs[last_offset].is_cursor_position);

  if (run_is_break_space (line->runs->data))
    {
      int space = ns_pango_glyph_string_get_width (((NsPangoLayoutRun *) line->runs->data)->glyphs);

      if (x_pos >= 0 && x_pos < space)
        x_pos = space;
    }
  if (run_is_break_space (g_slist_last (line->runs)->data))
    {
      int width = ns_pango_layout_line_get_width (line);
      int space = ns_pango_glyph_string_get_width (((NsPangoLayoutRun *) g_slist_last (line->runs)->data)->glyphs);

      if (x_pos >= width - space && x_pos < width)
        x_pos = width - space - 1;
    }

  /* This is a HACK. If a program only keeps track of cursor (etc)
   * indices and not the trailing flag, then the trailing index of the
   * last character on a wrapped line is identical to the leading
   * index of the next line. So, we fake it and set the trailing flag
   * to zero.
   *
   * That is, if the text is "now is the time", and is broken between
   * 'now' and 'is'
   *
   * Then when the cursor is actually at:
   *
   * n|o|w| |i|s|
   *              ^
   * we lie and say it is at:
   *
   * n|o|w| |i|s|
   *            ^
   *
   * So the cursor won't appear on the next line before 'the'.
   *
   * Actually, any program keeping cursor
   * positions with wrapped lines should distinguish leading and
   * trailing cursors.
   */
  tmp_list = layout->lines;
  while (tmp_list->data != line)
    tmp_list = tmp_list->next;

  if (tmp_list->next &&
      line->start_index + line->length == ((NsPangoLayoutLine *)tmp_list->next->data)->start_index)
    suppress_last_trailing = TRUE;
  else
    suppress_last_trailing = FALSE;

  if (x_pos < 0)
    {
      /* pick the leftmost char */
      if (index)
        *index = (line->resolved_dir == NS_PANGO_DIRECTION_LTR) ? first_index : last_index;
      /* and its leftmost edge */
      if (trailing)
        *trailing = (line->resolved_dir == NS_PANGO_DIRECTION_LTR || suppress_last_trailing) ? 0 : last_trailing;

      return FALSE;
    }

  tmp_list = line->runs;
  while (tmp_list)
    {
      NsPangoLayoutRun *run = tmp_list->data;
      int logical_width;

      logical_width = ns_pango_glyph_string_get_width (run->glyphs);

      if (x_pos >= start_pos && x_pos < start_pos + logical_width)
        {
          int offset;
          gboolean char_trailing;
          int grapheme_start_index;
          int grapheme_start_offset;
          int grapheme_end_offset;
          int pos;
          int char_index;

          ns_pango_glyph_string_x_to_index (run->glyphs,
                                         layout->text + run->item->offset, run->item->length,
                                         &run->item->analysis,
                                         x_pos - start_pos,
                                         &pos, &char_trailing);

          char_index = run->item->offset + pos;

          /* Convert from characters to graphemes */

          offset = g_utf8_pointer_to_offset (layout->text, layout->text + char_index);

          grapheme_start_offset = offset;
          grapheme_start_index = char_index;
          while (grapheme_start_offset > first_offset &&
                 !layout->log_attrs[grapheme_start_offset].is_cursor_position)
            {
              grapheme_start_index = g_utf8_prev_char (layout->text + grapheme_start_index) - layout->text;
              grapheme_start_offset--;
            }

          grapheme_end_offset = offset;
          do
            {
              grapheme_end_offset++;
            }
          while (grapheme_end_offset < end_offset &&
                 !layout->log_attrs[grapheme_end_offset].is_cursor_position);

          if (index)
            *index = grapheme_start_index;

          if (trailing)
            {
              if ((grapheme_end_offset == end_offset && suppress_last_trailing) ||
                  offset + char_trailing <= (grapheme_start_offset + grapheme_end_offset) / 2)
                *trailing = 0;
              else
                *trailing = grapheme_end_offset - grapheme_start_offset;
            }

          return TRUE;
        }

      start_pos += logical_width;
      tmp_list = tmp_list->next;
    }

  /* pick the rightmost char */
  if (index)
    *index = (line->resolved_dir == NS_PANGO_DIRECTION_LTR) ? last_index : first_index;

  /* and its rightmost edge */
  if (trailing)
    *trailing = (line->resolved_dir == NS_PANGO_DIRECTION_LTR && !suppress_last_trailing) ? last_trailing : 0;

  return FALSE;
}

static int
ns_pango_layout_line_get_width (NsPangoLayoutLine *line)
{
  int width = 0;
  GSList *tmp_list = line->runs;

  while (tmp_list)
    {
      NsPangoLayoutRun *run = tmp_list->data;

      width += ns_pango_glyph_string_get_width (run->glyphs);

      tmp_list = tmp_list->next;
    }

  return width;
}

/**
 * ns_pango_layout_line_get_x_ranges:
 * @line: a `NsPangoLayoutLine`
 * @start_index: Start byte index of the logical range. If this value
 *   is less than the start index for the line, then the first range
 *   will extend all the way to the leading edge of the layout. Otherwise,
 *   it will start at the leading edge of the first character.
 * @end_index: Ending byte index of the logical range. If this value is
 *   greater than the end index for the line, then the last range will
 *   extend all the way to the trailing edge of the layout. Otherwise,
 *   it will end at the trailing edge of the last character.
 * @ranges: (out) (array length=n_ranges) (transfer full): location to
 *   store a pointer to an array of ranges. The array will be of length
 *   `2*n_ranges`, with each range starting at `(*ranges)[2*n]` and of
 *   width `(*ranges)[2*n + 1] - (*ranges)[2*n]`. This array must be freed
 *   with g_free(). The coordinates are relative to the layout and are in
 *   Pango units.
 * @n_ranges: The number of ranges stored in @ranges
 *
 * Gets a list of visual ranges corresponding to a given logical range.
 *
 * This list is not necessarily minimal - there may be consecutive
 * ranges which are adjacent. The ranges will be sorted from left to
 * right. The ranges are with respect to the left edge of the entire
 * layout, not with respect to the line.
 */
void
ns_pango_layout_line_get_x_ranges (NsPangoLayoutLine  *line,
                                int               start_index,
                                int               end_index,
                                int             **ranges,
                                int              *n_ranges)
{
  gint line_start_index = 0;
  GSList *tmp_list;
  int range_count = 0;
  int accumulated_width = 0;
  int x_offset;
  int width, line_width;
  NsPangoAlignment alignment;

  g_return_if_fail (line != NULL);
  g_return_if_fail (line->layout != NULL);
  g_return_if_fail (start_index <= end_index);

  alignment = get_alignment (line->layout, line);

  width = line->layout->width;
  if (width == -1 && alignment != NS_PANGO_ALIGN_LEFT)
    {
      NsPangoRectangle logical_rect;
      ns_pango_layout_get_extents (line->layout, NULL, &logical_rect);
      width = logical_rect.width;
    }

  /* FIXME: The computations here could be optimized, by moving the
   * computations of the x_offset after we go through and figure
   * out where each range is.
   */

  {
    NsPangoRectangle logical_rect;
    ns_pango_layout_line_get_extents (line, NULL, &logical_rect);
    line_width = logical_rect.width;
  }

  get_x_offset (line->layout, line, width, line_width, &x_offset);

  line_start_index = line->start_index;

  /* Allocate the maximum possible size */
  if (ranges)
    *ranges = g_new (int, 2 * (2 + g_slist_length (line->runs)));

  if (x_offset > 0 &&
      ((line->resolved_dir == NS_PANGO_DIRECTION_LTR && start_index < line_start_index) ||
       (line->resolved_dir == NS_PANGO_DIRECTION_RTL && end_index > line_start_index + line->length)))
    {
      if (ranges)
        {
          (*ranges)[2*range_count] = 0;
          (*ranges)[2*range_count + 1] = x_offset;
        }

      range_count ++;
    }

  tmp_list = line->runs;
  while (tmp_list)
    {
      NsPangoLayoutRun *run = (NsPangoLayoutRun *)tmp_list->data;

      if (!run_is_break_space (run) &&
          (start_index < run->item->offset + run->item->length &&
           end_index > run->item->offset))
        {
          if (ranges)
            {
              int run_start_index = MAX (start_index, run->item->offset);
              int run_end_index = MIN (end_index, run->item->offset + run->item->length);
              int run_start_x, run_end_x;
              int attr_offset;

              g_assert (run_end_index > 0);

              /* Back the end_index off one since we want to find the trailing edge of the preceding character */

              run_end_index = g_utf8_prev_char (line->layout->text + run_end_index) - line->layout->text;

              /* Note: we simply assert here, since our items are all internally
               * created. If that ever changes, we need to add a fallback here.
               */
              g_assert (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_HAS_CHAR_OFFSET);
              attr_offset = ((NsPangoItemPrivate *)run->item)->char_offset;

              ns_pango_glyph_string_index_to_x_full (run->glyphs,
                                                  line->layout->text + run->item->offset,
                                                  run->item->length,
                                                  &run->item->analysis,
                                                  line->layout->log_attrs + attr_offset,
                                                  run_start_index - run->item->offset, FALSE,
                                                  &run_start_x);
              ns_pango_glyph_string_index_to_x_full (run->glyphs,
                                                  line->layout->text + run->item->offset,
                                                  run->item->length,
                                                  &run->item->analysis,
                                                  line->layout->log_attrs + attr_offset,
                                                  run_end_index - run->item->offset, TRUE,
                                                  &run_end_x);

              (*ranges)[2*range_count] = x_offset + accumulated_width + MIN (run_start_x, run_end_x);
              (*ranges)[2*range_count + 1] = x_offset + accumulated_width + MAX (run_start_x, run_end_x);
            }

          range_count++;
        }

      if (tmp_list->next)
        accumulated_width += ns_pango_glyph_string_get_width (run->glyphs);

      tmp_list = tmp_list->next;
    }

  if (x_offset + line_width < line->layout->width &&
      ((line->resolved_dir == NS_PANGO_DIRECTION_LTR && end_index > line_start_index + line->length) ||
       (line->resolved_dir == NS_PANGO_DIRECTION_RTL && start_index < line_start_index)))
    {
      if (ranges)
        {
          (*ranges)[2*range_count] = x_offset + line_width;
          (*ranges)[2*range_count + 1] = line->layout->width;
        }

      range_count ++;
    }

  if (n_ranges)
    *n_ranges = range_count;
}

int
ns_pango_font_get_legacy_ascent (NsPangoFont *font,
                                 int          content_height)
{
#ifdef __APPLE__
  NsPangoFontDescription *desc;
  const char *family;
  int extra = 0;

  if (!font)
    return 0;

  desc = ns_pango_font_describe (font);
  family = desc ? ns_pango_font_description_get_family (desc) : NULL;
  if (family &&
      (g_ascii_strcasecmp (family, "Times") == 0 ||
       g_ascii_strcasecmp (family, "Helvetica") == 0 ||
       g_ascii_strcasecmp (family, "Courier") == 0))
    extra = (int) floor (content_height * 0.15 / NS_PANGO_SCALE + 0.5) * NS_PANGO_SCALE;
  if (desc)
    ns_pango_font_description_free (desc);

  return extra;
#else
  (void) font;
  (void) content_height;
  return 0;
#endif
}

void
ns_pango_font_get_em_box (NsPangoFont *font,
                          int          em_size,
                          int         *ascent,
                          int         *descent)
{
  hb_font_t *hb_font = font ? ns_pango_font_get_hb_font (font) : NULL;
  double above = 0.88;
  double below = 0.12;

  if (hb_font)
    {
      hb_blob_t *blob = hb_face_reference_table (hb_font_get_face (hb_font), HB_TAG ('O','S','/','2'));
      unsigned int length;
      const guint8 *data = (const guint8 *) hb_blob_get_data (blob, &length);

      if (data && length >= 72)
        {
          int typo_ascent = (gint16) (data[68] << 8 | data[69]);
          int typo_descent = -(gint16) (data[70] << 8 | data[71]);

          if (typo_ascent > 0 && typo_descent >= 0)
            {
              above = (double) typo_ascent / (typo_ascent + typo_descent);
              below = 1.0 - above;
            }
        }
      hb_blob_destroy (blob);
    }

  *ascent = NS_PANGO_UNITS_CEIL ((int) (above * em_size));
  *descent = NS_PANGO_UNITS_CEIL ((int) (below * em_size));
}

void
ns_pango_layout_line_get_emphasis (NsPangoLayoutLine *line,
                                   int               *above,
                                   int               *below)
{
  *above = 0;
  *below = 0;

  for (GSList *l = line->runs; l; l = l->next)
    {
      NsPangoLayoutRun *run = l->data;
      ItemProperties properties;

      ns_pango_layout_get_item_properties (run->item, &properties);
      if (properties.shape_set)
        continue;
      if (properties.emphasis_room > 0)
        {
          int ascent, descent;

          ns_pango_font_get_em_box (run->item->analysis.font, 2 * properties.emphasis_room, &ascent, &descent);
          *above = MAX (*above, ascent + properties.emphasis_room + run->y_offset);
        }
      else if (properties.emphasis_room < 0)
        {
          NsPangoRectangle extents;

          ns_pango_font_get_glyph_extents (run->item->analysis.font, NS_PANGO_GLYPH_EMPTY, NULL, &extents);
          *below = MAX (*below, NS_PANGO_UNITS_ROUND (extents.y + extents.height) -
                                properties.emphasis_room - run->y_offset);
        }
    }
}

static void
ns_pango_line_get_text_em_box (NsPangoLayoutLine *line,
                               int               *above,
                               int               *below)
{
  *above = 0;
  *below = 0;

  for (GSList *l = line->runs; l; l = l->next)
    {
      NsPangoLayoutRun *run = l->data;
      hb_font_t *hb_font;
      ItemProperties properties;
      int x_scale = 0, y_scale = 0;
      int ascent, descent;

      ns_pango_layout_get_item_properties (run->item, &properties);
      hb_font = run->item->analysis.font ? ns_pango_font_get_hb_font (run->item->analysis.font) : NULL;
      if (properties.shape_set || !hb_font)
        continue;
      hb_font_get_scale (hb_font, &x_scale, &y_scale);
      y_scale = ABS (y_scale);
      ns_pango_font_get_em_box (run->item->analysis.font, y_scale, &ascent, &descent);
      *above = MAX (*above, ascent + run->y_offset);
      *below = MAX (*below, y_scale - ascent - run->y_offset);
    }
}

static void
ns_pango_layout_add_emphasis_room (NsPangoLayout *layout)
{
  int space = layout->emphasis_space_above;
  NsPangoLayoutLinePrivate *prev = NULL;
  int prev_under = 0;

  for (GSList *l = layout->lines; l; l = l->next)
    {
      NsPangoLayoutLine *line = l->data;
      NsPangoLayoutLinePrivate *private = (NsPangoLayoutLinePrivate *) line;
      NsPangoRectangle logical;
      int mark_above, mark_below, text_above, text_below, over, under;

      ns_pango_layout_line_get_extents (line, NULL, &logical);
      ns_pango_layout_line_get_emphasis (line, &mark_above, &mark_below);
      ns_pango_line_get_text_em_box (line, &text_above, &text_below);
      over = MAX (mark_above + logical.y, 0);
      under = MAX (mark_below - (logical.y + logical.height), 0);

      private->emphasis_above = MAX (over - space, 0);
      if (prev && prev_under > 0)
        {
          prev->emphasis_below = MAX (prev_under - MAX (- logical.y - MAX (text_above, mark_above), 0), 0);
          prev->cache_status = NOT_CACHED;
        }

      space = MAX (logical.y + logical.height - MAX (text_below, mark_below), 0);
      prev = private;
      prev_under = under;
      private->cache_status = NOT_CACHED;
    }

  if (prev)
    prev->emphasis_below = MAX (prev_under - layout->emphasis_space_below, 0);
}

int
ns_pango_font_get_letter_height (NsPangoFont *font,
                                 gboolean     capital)
{
  hb_font_t *hb_font = font ? ns_pango_font_get_hb_font (font) : NULL;
  hb_position_t height = 0;

  if (!hb_font ||
      !hb_ot_metrics_get_position (hb_font,
                                   capital ? HB_OT_METRICS_TAG_CAP_HEIGHT
                                           : HB_OT_METRICS_TAG_X_HEIGHT,
                                   &height))
    return 0;

  return MAX (height, 0);
}

static void
ns_pango_round_content_area (NsPangoRectangle *rect,
                             int               baseline_shift,
                             NsPangoFont      *font)
{
  int ascent = NS_PANGO_UNITS_ROUND (baseline_shift - rect->y);
  int descent = NS_PANGO_UNITS_ROUND (rect->y + rect->height - baseline_shift);

  ascent += ns_pango_font_get_legacy_ascent (font, ascent + descent);
  rect->y = baseline_shift - ascent;
  rect->height = ascent + descent;
}

static void
ns_pango_apply_line_height (NsPangoRectangle *rect,
                            int               line_height)
{
  int above = NS_PANGO_UNITS_FLOOR ((line_height - rect->height) / 2);

  rect->y -= above;
  rect->height = line_height;
}

static int
ns_pango_font_line_gap (NsPangoFont *font)
{
  NsPangoFontMetrics *metrics = _ns_pango_font_get_base_metrics (font, NULL);
  int gap;

  if (!metrics)
    return 0;
  gap = ns_pango_font_metrics_get_height (metrics) -
        ns_pango_font_metrics_get_ascent (metrics) -
        ns_pango_font_metrics_get_descent (metrics);
  ns_pango_font_metrics_unref (metrics);

  return MAX (0, NS_PANGO_UNITS_ROUND (gap));
}

static void
ns_pango_run_css_box (NsPangoLayoutRun *run,
                      NsPangoRectangle *box,
                      int               absolute_line_height,
                      float             line_height_factor)
{
  NsPangoFont *font = run->item->analysis.font;
  NsPangoFont *strut_font = ns_pango_analysis_get_strut_font (&run->item->analysis);
  gboolean fallback = absolute_line_height != 0 &&
                      strut_font && strut_font != font &&
                      !(run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_CENTERED_BASELINE);
  int y_offset = run->y_offset;
  NsPangoRectangle own = *box;
  int line_height;

  if (fallback)
    {
      NsPangoRectangle strut;

      ns_pango_font_get_glyph_extents (strut_font, NS_PANGO_GLYPH_EMPTY, NULL, &strut);
      box->y = strut.y - y_offset;
      box->height = strut.height;
    }

  ns_pango_round_content_area (box, -y_offset, fallback ? strut_font : font);

  if (absolute_line_height != 0)
    line_height = absolute_line_height;
  else
    line_height = ceilf (line_height_factor * box->height);
  ns_pango_apply_line_height (box, line_height);

  if (fallback && line_height_factor != 0.0)
    {
      int spacing, top, bottom;

      ns_pango_round_content_area (&own, -y_offset, font);
      spacing = MAX ((int) ceilf (line_height_factor * own.height),
                     own.height + ns_pango_font_line_gap (font));
      ns_pango_apply_line_height (&own, spacing);
      top = MIN (box->y, own.y);
      bottom = MAX (box->y + box->height, own.y + own.height);
      box->y = top;
      box->height = bottom - top;
    }
}

void
ns_pango_layout_run_get_css_extents (NsPangoLayoutRun *run,
                                     int               line_height,
                                     gboolean          normal,
                                     int              *above,
                                     int              *below)
{
  NsPangoRectangle box;

  ns_pango_glyph_string_extents (run->glyphs, run->item->analysis.font, NULL, &box);
  box.y -= run->y_offset;
  ns_pango_run_css_box (run, &box, line_height, normal ? 1.0 : 0.0);
  *above = -box.y;
  *below = box.y + box.height;
}

static void
ns_pango_layout_get_empty_extents_and_height_at_index (NsPangoLayout    *layout,
                                                    int             index,
                                                    NsPangoRectangle *logical_rect,
                                                    gboolean        apply_line_height,
                                                    int             *height)
{
  if (logical_rect)
    {
      NsPangoFont *font;
      NsPangoFontDescription *font_desc = NULL;
      gboolean free_font_desc = FALSE;
      double line_height_factor = 0.0;
      int absolute_line_height = 0;

      font_desc = ns_pango_context_get_font_description (layout->context);

      if (layout->font_desc)
        {
          font_desc = ns_pango_font_description_copy_static (font_desc);
          ns_pango_font_description_merge (font_desc, layout->font_desc, TRUE);
          free_font_desc = TRUE;
        }

      /* Find the font description for this line
       */
      if (layout->attrs)
        {
          NsPangoAttrIterator iter;
          int start, end;

          _ns_pango_attr_list_get_iterator (layout->attrs, &iter);

          do
            {
              ns_pango_attr_iterator_range (&iter, &start, &end);

              if (start <= index && index < end)
                {
                  NsPangoAttribute *attr;

                  if (!free_font_desc)
                    {
                      font_desc = ns_pango_font_description_copy_static (font_desc);
                      free_font_desc = TRUE;
                    }

                  ns_pango_attr_iterator_get_font (&iter, font_desc, NULL, NULL);

                  attr = ns_pango_attr_iterator_get (&iter, NS_PANGO_ATTR_LINE_HEIGHT);
                  if (attr)
                    line_height_factor = ((NsPangoAttrFloat *)attr)->value;

                  attr = ns_pango_attr_iterator_get (&iter, NS_PANGO_ATTR_ABSOLUTE_LINE_HEIGHT);
                  if (attr)
                    absolute_line_height = ((NsPangoAttrInt *)attr)->value;

                  break;
                }

            }
          while (ns_pango_attr_iterator_next (&iter));

          _ns_pango_attr_iterator_destroy (&iter);
        }

      font = ns_pango_context_load_font (layout->context, font_desc);
      if (font)
        {
          NsPangoFontMetrics *metrics;

          metrics = _ns_pango_font_get_base_metrics (font,
                                            ns_pango_context_get_language (layout->context));

          if (metrics)
            {
              logical_rect->y = - ns_pango_font_metrics_get_ascent (metrics);
              logical_rect->height = - logical_rect->y + ns_pango_font_metrics_get_descent (metrics);
              if (height)
                *height = ns_pango_font_metrics_get_height (metrics);

              ns_pango_font_metrics_unref (metrics);

              if (apply_line_height &&
                  (absolute_line_height != 0 || line_height_factor != 0.0))
                {
                  int line_height;

                  ns_pango_round_content_area (logical_rect, 0, font);
                  line_height = MAX (absolute_line_height, ceilf (line_height_factor * logical_rect->height));
                  ns_pango_apply_line_height (logical_rect, line_height);
                }
            }
          else
            {
              logical_rect->y = 0;
              logical_rect->height = 0;
            }
          g_object_unref (font);
        }
      else
        {
          logical_rect->y = 0;
          logical_rect->height = 0;
        }

      if (free_font_desc)
        ns_pango_font_description_free (font_desc);

      logical_rect->x = 0;
      logical_rect->width = 0;
    }
}

static gboolean
ns_pango_layout_get_strut (NsPangoLayout    *layout,
                           NsPangoRectangle *strut)
{
  if (!layout || layout->strut_line_height <= 0)
    return FALSE;

  if (!layout->strut_rect_cached)
    {
      NsPangoFontDescription *font_desc;
      NsPangoFont *font;
      gboolean free_font_desc = FALSE;

      layout->strut_rect.x = 0;
      layout->strut_rect.y = 0;
      layout->strut_rect.width = 0;
      layout->strut_rect.height = 0;

      font_desc = ns_pango_context_get_font_description (layout->context);
      if (layout->font_desc)
        {
          font_desc = ns_pango_font_description_copy_static (font_desc);
          ns_pango_font_description_merge (font_desc, layout->font_desc, TRUE);
          free_font_desc = TRUE;
        }

      font = ns_pango_context_load_font (layout->context, font_desc);
      if (font)
        {
          NsPangoFontMetrics *metrics =
            _ns_pango_font_get_base_metrics (font, ns_pango_context_get_language (layout->context));

          if (metrics)
            {
              layout->strut_rect.y = - ns_pango_font_metrics_get_ascent (metrics);
              layout->strut_rect.height = ns_pango_font_metrics_get_ascent (metrics) +
                                          ns_pango_font_metrics_get_descent (metrics);
              ns_pango_round_content_area (&layout->strut_rect, 0, font);
              ns_pango_apply_line_height (&layout->strut_rect, layout->strut_line_height);
              ns_pango_font_metrics_unref (metrics);
            }
          g_object_unref (font);
        }

      if (free_font_desc)
        ns_pango_font_description_free (font_desc);

      layout->strut_rect_cached = TRUE;
    }

  *strut = layout->strut_rect;
  return strut->height > 0;
}

static void
ns_pango_layout_unite_strut (NsPangoLayout    *layout,
                             NsPangoRectangle *logical_rect)
{
  NsPangoRectangle strut;
  int top, bottom;

  if (!ns_pango_layout_get_strut (layout, &strut))
    return;

  top = MIN (logical_rect->y, strut.y);
  bottom = MAX (logical_rect->y + logical_rect->height, strut.y + strut.height);
  logical_rect->y = top;
  logical_rect->height = bottom - top;
}

static void
ns_pango_layout_run_get_extents_and_height (NsPangoLayoutRun *run,
                                         NsPangoRectangle *run_ink,
                                         NsPangoRectangle *run_logical,
                                         NsPangoRectangle *line_logical,
                                         int            *height)
{
  NsPangoRectangle logical;
  ItemProperties properties;
  NsPangoFontMetrics *metrics = NULL;
  gboolean has_underline;
  gboolean has_overline;
  int y_offset;

  if (G_UNLIKELY (!run_ink && !run_logical && !line_logical && !height))
    return;

  if (G_UNLIKELY (run_is_break_space (run)))
    {
      NsPangoRectangle space = { 0, 0, ns_pango_glyph_string_get_width (run->glyphs), 0 };

      if (run_ink)
        *run_ink = space;
      if (run_logical)
        *run_logical = space;
      if (line_logical)
        *line_logical = space;
      if (height)
        *height = 0;
      return;
    }

  ns_pango_layout_get_item_properties (run->item, &properties);

  has_underline = properties.uline_single || properties.uline_double ||
                  properties.uline_low || properties.uline_error;
  has_overline = properties.oline_single;

  if (!run_logical && (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_CENTERED_BASELINE))
    run_logical = &logical;

  if (!run_logical && (has_underline || has_overline || properties.strikethrough))
    run_logical = &logical;

  if (!run_logical && line_logical)
    run_logical = &logical;

  if (properties.shape_set && !(run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_IS_ELLIPSIS))
    _ns_pango_shape_get_extents (run->item->num_chars,
                              properties.shape_ink_rect,
                              properties.shape_logical_rect,
                              run_ink, run_logical);
  else
    ns_pango_glyph_string_extents (run->glyphs, run->item->analysis.font,
                                run_ink, run_logical);

  if (run_ink && (has_underline || has_overline || properties.strikethrough))
    {
      int underline_thickness;
      int underline_position;
      int strikethrough_thickness;
      int strikethrough_position;
      int new_pos;

      if (!metrics)
        metrics = _ns_pango_font_get_base_metrics (run->item->analysis.font,
                                          run->item->analysis.language);

      underline_thickness = ns_pango_font_metrics_get_underline_thickness (metrics);
      underline_position = ns_pango_font_metrics_get_underline_position (metrics);
      strikethrough_thickness = ns_pango_font_metrics_get_strikethrough_thickness (metrics);
      strikethrough_position = ns_pango_font_metrics_get_strikethrough_position (metrics);

      /* the underline/strikethrough takes x,width of logical_rect.  reflect
       * that into ink_rect.
       */
      new_pos = MIN (run_ink->x, run_logical->x);
      run_ink->width = MAX (run_ink->x + run_ink->width, run_logical->x + run_logical->width) - new_pos;
      run_ink->x = new_pos;

      /* We should better handle the case of height==0 in the following cases.
       * If run_ink->height == 0, we should adjust run_ink->y appropriately.
       */

      if (properties.strikethrough)
        {
          if (run_ink->height == 0)
            {
              run_ink->height = strikethrough_thickness;
              run_ink->y = -strikethrough_position;
            }
        }

      if (properties.oline_single)
        {
          run_ink->y -= underline_thickness;
          run_ink->height += underline_thickness;
        }

      if (properties.uline_low)
        run_ink->height += 2 * underline_thickness;
      if (properties.uline_single)
        run_ink->height = MAX (run_ink->height,
                               underline_thickness - underline_position - run_ink->y);
      if (properties.uline_double)
        run_ink->height = MAX (run_ink->height,
                                 3 * underline_thickness - underline_position - run_ink->y);
      if (properties.uline_error)
        run_ink->height = MAX (run_ink->height,
                               3 * underline_thickness - underline_position - run_ink->y);
    }

  if (height)
    {
      if (ns_pango_analysis_get_size_font (&run->item->analysis))
        {
          NsPangoFontMetrics *height_metrics;
          double xscale, yscale;

          height_metrics = _ns_pango_font_get_base_metrics (ns_pango_analysis_get_size_font (&run->item->analysis),
                                                   run->item->analysis.language);

          ns_pango_font_get_scale_factors (ns_pango_analysis_get_size_font (&run->item->analysis), &xscale, &yscale);
          *height = ns_pango_font_metrics_get_height (height_metrics) * MAX (xscale, yscale);

          ns_pango_font_metrics_unref (height_metrics);
        }
      else
        {
          double xscale, yscale;

          if (!metrics)
            metrics = _ns_pango_font_get_base_metrics (run->item->analysis.font,
                                              run->item->analysis.language);

          ns_pango_font_get_scale_factors (run->item->analysis.font, &xscale, &yscale);
          *height = ns_pango_font_metrics_get_height (metrics) * MAX (xscale, yscale);
        }
    }

  y_offset = run->y_offset;

  if (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_CENTERED_BASELINE)
    {
      gboolean is_hinted = (run_logical->y & run_logical->height & (NS_PANGO_SCALE - 1)) == 0;
      int adjustment = run_logical->y + run_logical->height / 2;

      if (is_hinted)
        adjustment = NS_PANGO_UNITS_ROUND (adjustment);

      y_offset += adjustment;
    }

  if (run_ink)
    run_ink->y -= y_offset;

  if (run_logical)
    run_logical->y -= y_offset;

  if (line_logical)
    {
      *line_logical = *run_logical;

      if (properties.absolute_line_height != 0 || properties.line_height != 0.0)
        {
          if (properties.shape_set)
            {
              int line_height, leading;

              if (properties.absolute_line_height != 0)
                line_height = properties.absolute_line_height;
              else
                line_height = ceilf (properties.line_height * line_logical->height);
              leading = line_height - line_logical->height;
              line_logical->y -= leading / 2;
              line_logical->height += leading;
            }
          else
            ns_pango_run_css_box (run, line_logical,
                                  properties.absolute_line_height,
                                  properties.line_height);
        }
    }

  if (metrics)
    ns_pango_font_metrics_unref (metrics);
}

static void
ns_pango_layout_line_get_extents_and_height (NsPangoLayoutLine *line,
                                          NsPangoRectangle  *ink_rect,
                                          NsPangoRectangle  *logical_rect,
                                          int             *height)
{
  NsPangoLayoutLinePrivate *private = (NsPangoLayoutLinePrivate *)line;
  GSList *tmp_list;
  int x_pos = 0;
  gboolean caching = FALSE;
  gboolean has_text_run = FALSE;

  g_return_if_fail (LINE_IS_VALID (line));

  if (G_UNLIKELY (!ink_rect && !logical_rect && !height))
    return;

  switch (private->cache_status)
    {
    case CACHED:
      if (ink_rect)
        *ink_rect = private->ink_rect;
      if (logical_rect)
        *logical_rect = private->logical_rect;
      if (height)
        *height = private->height;
      return;

    case NOT_CACHED:
      caching = TRUE;
      if (!ink_rect)
        ink_rect = &private->ink_rect;
      if (!logical_rect)
        logical_rect = &private->logical_rect;
      if (!height)
        height = &private->height;
      break;

    case LEAKED:
    default:
      break;
    }

  if (ink_rect)
    {
      ink_rect->x = 0;
      ink_rect->y = 0;
      ink_rect->width = 0;
      ink_rect->height = 0;
    }

  if (logical_rect)
    {
      logical_rect->x = 0;
      logical_rect->y = 0;
      logical_rect->width = 0;
      logical_rect->height = 0;
    }

  if (height)
    *height = 0;

  tmp_list = line->runs;
  while (tmp_list)
    {
      NsPangoLayoutRun *run = tmp_list->data;
      int new_pos;
      NsPangoRectangle run_ink;
      NsPangoRectangle run_logical;
      int run_height;

      ns_pango_layout_run_get_extents_and_height (run,
                                               ink_rect ? &run_ink : NULL,
                                               NULL,
                                               &run_logical,
                                               height ? &run_height : NULL);

      if (ink_rect)
        {
          if (ink_rect->width == 0 || ink_rect->height == 0)
            {
              *ink_rect = run_ink;
              ink_rect->x += x_pos;
            }
          else if (run_ink.width != 0 && run_ink.height != 0)
            {
              new_pos = MIN (ink_rect->x, x_pos + run_ink.x);
              ink_rect->width = MAX (ink_rect->x + ink_rect->width,
                                     x_pos + run_ink.x + run_ink.width) - new_pos;
              ink_rect->x = new_pos;

              new_pos = MIN (ink_rect->y, run_ink.y);
              ink_rect->height = MAX (ink_rect->y + ink_rect->height,
                                      run_ink.y + run_ink.height) - new_pos;
              ink_rect->y = new_pos;
            }
        }

      if (logical_rect)
        {
          new_pos = MIN (logical_rect->x, x_pos + run_logical.x);
          logical_rect->width = MAX (logical_rect->x + logical_rect->width,
                                     x_pos + run_logical.x + run_logical.width) - new_pos;
          logical_rect->x = new_pos;

          if (!has_text_run && !run_is_break_space (run))
            {
              logical_rect->y = run_logical.y;
              logical_rect->height = run_logical.height;
            }
          else if (!run_is_break_space (run))
            {
              new_pos = MIN (logical_rect->y, run_logical.y);
              logical_rect->height = MAX (logical_rect->y + logical_rect->height,
                                          run_logical.y + run_logical.height) - new_pos;
              logical_rect->y = new_pos;
            }
        }

      if (height)
        *height = MAX (*height, abs (run_height));

      has_text_run |= !run_is_break_space (run);
      x_pos += run_logical.width;
      tmp_list = tmp_list->next;
    }

  if (!has_text_run)
    {
      NsPangoRectangle r, *rect;
      int width = logical_rect ? logical_rect->width : 0;

      rect = logical_rect ? logical_rect : &r;
      ns_pango_layout_get_empty_extents_and_height_at_index (line->layout, line->start_index, rect, TRUE, height);
      rect->width = width;
    }

  if (logical_rect)
    {
      ns_pango_layout_unite_strut (line->layout, logical_rect);
      logical_rect->y -= private->emphasis_above;
      logical_rect->height += private->emphasis_above + private->emphasis_below;
    }

  if (caching)
    {
      if (&private->ink_rect != ink_rect)
        private->ink_rect = *ink_rect;
      if (&private->logical_rect != logical_rect)
        private->logical_rect = *logical_rect;
      if (&private->height != height)
        private->height = *height;
      private->cache_status = CACHED;
    }
}

/**
 * ns_pango_layout_line_get_extents:
 * @line: a `NsPangoLayoutLine`
 * @ink_rect: (out) (optional): rectangle used to store the extents of
 *   the glyph string as drawn
 * @logical_rect: (out) (optional): rectangle used to store the logical
 *   extents of the glyph string
 *
 * Computes the logical and ink extents of a layout line.
 *
 * See [method@Pango.Font.get_glyph_extents] for details
 * about the interpretation of the rectangles.
 */
void
ns_pango_layout_line_get_extents (NsPangoLayoutLine *line,
                               NsPangoRectangle  *ink_rect,
                               NsPangoRectangle  *logical_rect)
{
  ns_pango_layout_line_get_extents_and_height (line, ink_rect, logical_rect, NULL);
}

static NsPangoLayoutLine *
ns_pango_layout_line_new (NsPangoLayout *layout)
{
  NsPangoLayoutLinePrivate *private = g_slice_new (NsPangoLayoutLinePrivate);

  private->ref_count = 1;
  private->line.layout = layout;
  private->line.runs = NULL;
  private->line.length = 0;
  private->cache_status = NOT_CACHED;
  private->emphasis_above = 0;
  private->emphasis_below = 0;

  /* Note that we leave start_index, resolved_dir, and is_paragraph_start
   *  uninitialized */

  return (NsPangoLayoutLine *) private;
}

/*
 * NB: This implement the exact same algorithm as
 *     reorder-items.c:ns_pango_reorder_items().
 */
static GSList *
reorder_runs_recurse (GSList *items,
                      int     n_items)
{
  GSList *tmp_list, *level_start_node;
  int i, level_start_i;
  int min_level = G_MAXINT;
  GSList *result = NULL;

  if (n_items == 0)
    return NULL;

  tmp_list = items;
  for (i=0; i<n_items; i++)
    {
      NsPangoLayoutRun *run = tmp_list->data;

      min_level = MIN (min_level, run->item->analysis.level);

      tmp_list = tmp_list->next;
    }

  level_start_i = 0;
  level_start_node = items;
  tmp_list = items;
  for (i=0; i<n_items; i++)
    {
      NsPangoLayoutRun *run = tmp_list->data;

      if (run->item->analysis.level == min_level)
        {
          if (min_level % 2)
            {
              if (i > level_start_i)
                result = g_slist_concat (reorder_runs_recurse (level_start_node, i - level_start_i), result);
              result = g_slist_prepend (result, run);
            }
          else
            {
              if (i > level_start_i)
                result = g_slist_concat (result, reorder_runs_recurse (level_start_node, i - level_start_i));
              result = g_slist_append (result, run);
            }

          level_start_i = i + 1;
          level_start_node = tmp_list->next;
        }

      tmp_list = tmp_list->next;
    }

  if (min_level % 2)
    {
      if (i > level_start_i)
        result = g_slist_concat (reorder_runs_recurse (level_start_node, i - level_start_i), result);
    }
  else
    {
      if (i > level_start_i)
        result = g_slist_concat (result, reorder_runs_recurse (level_start_node, i - level_start_i));
    }

  return result;
}

static void
ns_pango_layout_line_reorder (NsPangoLayoutLine *line)
{
  GSList *logical_runs = line->runs;
  GSList *tmp_list;
  gboolean all_even, all_odd;
  guint8 level_or = 0, level_and = 1;
  int length = 0;

  /* Check if all items are in the same direction, in that case, the
   * line does not need modification and we can avoid the expensive
   * reorder runs recurse procedure.
   */
  for (tmp_list = logical_runs; tmp_list != NULL; tmp_list = tmp_list->next)
    {
      NsPangoLayoutRun *run = tmp_list->data;

      level_or |= run->item->analysis.level;
      level_and &= run->item->analysis.level;

      length++;
    }

  /* If none of the levels had the LSB set, all numbers were even. */
  all_even = (level_or & 0x1) == 0;

  /* If all of the levels had the LSB set, all numbers were odd. */
  all_odd = (level_and & 0x1) == 1;

  if (!all_even && !all_odd)
    {
      line->runs = reorder_runs_recurse (logical_runs, length);
      g_slist_free (logical_runs);
    }
  else if (all_odd)
      line->runs = g_slist_reverse (logical_runs);
}

static void
pad_glyphstring_right (NsPangoGlyphString *glyphs,
                       ParaBreakState   *state,
                       int               adjustment)
{
  int glyph = glyphs->num_glyphs - 1;

  while (glyph >= 0 && glyphs->glyphs[glyph].geometry.width == 0)
    glyph--;

  if (glyph < 0)
    return;

  state->remaining_width -= adjustment;
  glyphs->glyphs[glyph].geometry.width += adjustment;
  if (glyphs->glyphs[glyph].geometry.width < 0)
    {
      state->remaining_width += glyphs->glyphs[glyph].geometry.width;
      glyphs->glyphs[glyph].geometry.width = 0;
    }
}

static void
pad_glyphstring_left (NsPangoGlyphString *glyphs,
                      ParaBreakState   *state,
                      int               adjustment)
{
  int glyph = 0;

  while (glyph < glyphs->num_glyphs && glyphs->glyphs[glyph].geometry.width == 0)
    glyph++;

  if (glyph == glyphs->num_glyphs)
    return;

  state->remaining_width -= adjustment;
  glyphs->glyphs[glyph].geometry.width += adjustment;
  glyphs->glyphs[glyph].geometry.x_offset += adjustment;
}

static gboolean
is_tab_run (NsPangoLayout    *layout,
            NsPangoLayoutRun *run)
{
  return (layout->text[run->item->offset] == '\t');
}

static void
add_missing_hyphen (NsPangoLayoutLine *line,
                    ParaBreakState  *state,
                    NsPangoLayoutRun  *run)
{
  NsPangoLayout *layout = line->layout;
  NsPangoItem *item = run->item;
  int line_chars;

  line_chars = 0;
  for (GSList *l = line->runs; l; l = l->next)
    {
      NsPangoLayoutRun *r = l->data;

      if (r)
        line_chars += r->item->num_chars;
    }

  if (layout->log_attrs[state->line_start_offset + line_chars].break_inserts_hyphen &&
      !(item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN))
    {
      int width;
      int start_offset;

      DEBUG1("add a missing hyphen");
      /* The last run fit onto the line without breaking it, but it still needs a hyphen */

      width = ns_pango_glyph_string_get_width (run->glyphs);

      /* Ugly, shape_run uses state->start_offset, so temporarily rewind things
       * to the state before the run was inserted. Otherwise, we end up passing
       * the wrong log attrs to the shaping machinery.
       */
      start_offset = state->start_offset;
      state->start_offset = state->line_start_offset + line_chars - item->num_chars;

      ns_pango_glyph_string_free (run->glyphs);
      item->analysis.flags |= NS_PANGO_ANALYSIS_FLAG_NEED_HYPHEN;
      run->glyphs = shape_run (line, state, item);

      state->start_offset = start_offset;

      state->remaining_width += ns_pango_glyph_string_get_width (run->glyphs) - width;
    }
}

static NsPangoShowFlags
find_show_flags (const NsPangoAnalysis *analysis)
{
  GSList *l;
  NsPangoShowFlags flags = 0;

  for (l = analysis->extra_attrs; l; l = l->next)
    {
      NsPangoAttribute *attr = l->data;

      if (attr->klass->type == NS_PANGO_ATTR_SHOW)
        flags |= ((NsPangoAttrInt*)attr)->value;
    }

  return flags;
}

static gboolean
run_is_glued_to_previous (const NsPangoLayoutRun *run)
{
  for (const GSList *l = run->item->analysis.extra_attrs; l; l = l->next)
    {
      const NsPangoAttribute *attr = l->data;

      if (attr->klass->type == NS_PANGO_ATTR_BREAK_GLUE &&
          attr->start_index == (guint) run->item->offset)
        return ((const NsPangoAttrInt *) attr)->value == NS_PANGO_GLUE_PREVIOUS;
    }

  return FALSE;
}

static void
zero_line_final_space (NsPangoLayoutLine *line,
                       ParaBreakState  *state,
                       NsPangoLayoutRun  *run,
                       int                chars_after)
{
  NsPangoLayout *layout = line->layout;
  NsPangoItem *item = run->item;
  NsPangoGlyphString *glyphs;
  int glyph;

  glyphs = run->glyphs;
  glyph = item->analysis.level % 2 ? 0 : glyphs->num_glyphs - 1;

  if (glyphs->glyphs[glyph].glyph == NS_PANGO_GET_UNKNOWN_GLYPH (0x2028))
    {
      NsPangoShowFlags show_flags;

      show_flags = find_show_flags (&item->analysis);

      if ((show_flags & NS_PANGO_SHOW_LINE_BREAKS) != 0)
        {
          DEBUG1 ("zero final space: visible space");
          return; /* this LS is visible */
        }
    }

  /* if the final char of line forms a cluster, and it's
   * a whitespace char, zero its glyph's width as it's been wrapped
   */
  if (glyphs->num_glyphs < 1 || state->start_offset <= chars_after ||
      !layout->log_attrs[state->start_offset - 1 - chars_after].is_white)
    {
      DEBUG1 ("zero final space: not whitespace");
      return;
    }

  if (glyphs->num_glyphs >= 2 &&
      glyphs->log_clusters[glyph] == glyphs->log_clusters[glyph + (item->analysis.level % 2 ? 1 : -1)])
    {

      DEBUG1 ("zero final space: its a cluster");
      return;
    }

  DEBUG1 ("zero line final space: collapsing the space");
  glyphs->glyphs[glyph].geometry.width = 0;
  glyphs->glyphs[glyph].glyph = NS_PANGO_GLYPH_EMPTY;
}

static void
justify_clusters (NsPangoLayoutLine *line,
                  ParaBreakState  *state)
{
  const gchar *text = line->layout->text;
  const NsPangoLogAttr *log_attrs = line->layout->log_attrs;

  int total_remaining_width, total_gaps = 0;
  int added_so_far, gaps_so_far;
  gboolean is_hinted;
  GSList *run_iter;
  enum {
    MEASURE,
    ADJUST
  } mode;

  total_remaining_width = state->remaining_width;
  if (total_remaining_width <= 0)
    return;

  /* hint to full pixel if total remaining width was so */
  is_hinted = (total_remaining_width & (NS_PANGO_SCALE - 1)) == 0;

  for (mode = MEASURE; mode <= ADJUST; mode++)
    {
      gboolean leftedge = TRUE;
      NsPangoGlyphString *rightmost_glyphs = NULL;
      int rightmost_space = 0;
      int residual = 0;

      added_so_far = 0;
      gaps_so_far = 0;

      for (run_iter = line->runs; run_iter; run_iter = run_iter->next)
        {
          NsPangoLayoutRun *run = run_iter->data;
          NsPangoGlyphString *glyphs = run->glyphs;
          NsPangoGlyphItemIter cluster_iter;
          gboolean have_cluster;
          int dir;
          int offset;

          dir = run->item->analysis.level % 2 == 0 ? +1 : -1;

          /* Note: we simply assert here, since our items are all internally
           * created. If that ever changes, we need to add a fallback here.
           */
          g_assert (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_HAS_CHAR_OFFSET);
          offset = ((NsPangoItemPrivate *)run->item)->char_offset;

          for (have_cluster = dir > 0 ?
                 ns_pango_glyph_item_iter_init_start (&cluster_iter, run, text) :
                 ns_pango_glyph_item_iter_init_end   (&cluster_iter, run, text);
               have_cluster;
               have_cluster = dir > 0 ?
                 ns_pango_glyph_item_iter_next_cluster (&cluster_iter) :
                 ns_pango_glyph_item_iter_prev_cluster (&cluster_iter))
            {
              int i;
              int width = 0;

              /* don't expand in the middle of graphemes */
              if (!log_attrs[offset + cluster_iter.start_char].is_cursor_position)
                continue;

              for (i = cluster_iter.start_glyph; i != cluster_iter.end_glyph; i += dir)
                width += glyphs->glyphs[i].geometry.width;

              /* also don't expand zero-width clusters. */
              if (width == 0)
                continue;

              gaps_so_far++;

              if (mode == ADJUST)
                {
                  int leftmost, rightmost;
                  int adjustment, space_left, space_right;

                  adjustment = total_remaining_width / total_gaps + residual;
                  if (is_hinted)
                  {
                    int old_adjustment = adjustment;
                    adjustment = NS_PANGO_UNITS_ROUND (adjustment);
                    residual = old_adjustment - adjustment;
                  }
                  /* distribute to before/after */
                  distribute_letter_spacing (adjustment, &space_left, &space_right);

                  if (cluster_iter.start_glyph < cluster_iter.end_glyph)
                  {
                    /* LTR */
                    leftmost  = cluster_iter.start_glyph;
                    rightmost = cluster_iter.end_glyph - 1;
                  }
                  else
                  {
                    /* RTL */
                    leftmost  = cluster_iter.end_glyph + 1;
                    rightmost = cluster_iter.start_glyph;
                  }
                  /* Don't add to left-side of left-most glyph of left-most non-zero run. */
                  if (leftedge)
                    leftedge = FALSE;
                  else
                  {
                    glyphs->glyphs[leftmost].geometry.width    += space_left ;
                    glyphs->glyphs[leftmost].geometry.x_offset += space_left ;
                    added_so_far += space_left;
                  }
                  /* Don't add to right-side of right-most glyph of right-most non-zero run. */
                  {
                    /* Save so we can undo later. */
                    rightmost_glyphs = glyphs;
                    rightmost_space = space_right;

                    glyphs->glyphs[rightmost].geometry.width  += space_right;
                    added_so_far += space_right;
                  }
                }
            }
        }

      if (mode == MEASURE)
        {
          total_gaps = gaps_so_far - 1;

          if (total_gaps == 0)
            {
              /* a single cluster, can't really justify it */
              return;
            }
        }
      else /* mode == ADJUST */
        {
          if (rightmost_glyphs)
           {
             rightmost_glyphs->glyphs[rightmost_glyphs->num_glyphs - 1].geometry.width -= rightmost_space;
             added_so_far -= rightmost_space;
           }
        }
    }

  state->remaining_width -= added_so_far;
}

static void
justify_words (NsPangoLayoutLine *line,
               ParaBreakState  *state)
{
  const gchar *text = line->layout->text;
  const NsPangoLogAttr *log_attrs = line->layout->log_attrs;

  int total_remaining_width, total_space_width = 0;
  int added_so_far, spaces_so_far;
  gboolean is_hinted;
  GSList *run_iter;
  enum {
    MEASURE,
    ADJUST
  } mode;

  total_remaining_width = state->remaining_width;
  if (total_remaining_width <= 0)
    return;

  /* hint to full pixel if total remaining width was so */
  is_hinted = (total_remaining_width & (NS_PANGO_SCALE - 1)) == 0;

  for (mode = MEASURE; mode <= ADJUST; mode++)
    {
      added_so_far = 0;
      spaces_so_far = 0;

      for (run_iter = line->runs; run_iter; run_iter = run_iter->next)
        {
          NsPangoLayoutRun *run = run_iter->data;
          NsPangoGlyphString *glyphs = run->glyphs;
          NsPangoGlyphItemIter cluster_iter;
          gboolean have_cluster;
          int offset;

          /* Note: we simply assert here, since our items are all internally
           * created. If that ever changes, we need to add a fallback here.
           */
          g_assert (run->item->analysis.flags & NS_PANGO_ANALYSIS_FLAG_HAS_CHAR_OFFSET);
          offset = ((NsPangoItemPrivate *)run->item)->char_offset;

          for (have_cluster = ns_pango_glyph_item_iter_init_start (&cluster_iter, run, text);
               have_cluster;
               have_cluster = ns_pango_glyph_item_iter_next_cluster (&cluster_iter))
            {
              int i;
              int dir;

              if (!log_attrs[offset + cluster_iter.start_char].is_expandable_space)
                continue;

              dir = (cluster_iter.start_glyph < cluster_iter.end_glyph) ? 1 : -1;
              for (i = cluster_iter.start_glyph; i != cluster_iter.end_glyph; i += dir)
                {
                  int glyph_width = glyphs->glyphs[i].geometry.width;

                  if (glyph_width == 0)
                    continue;

                  spaces_so_far += glyph_width;

                  if (mode == ADJUST)
                    {
                      int adjustment;

                      adjustment = ((guint64) spaces_so_far * total_remaining_width) / total_space_width - added_so_far;
                      if (is_hinted)
                        adjustment = NS_PANGO_UNITS_ROUND (adjustment);

                      glyphs->glyphs[i].geometry.width += adjustment;
                      added_so_far += adjustment;
                    }
                }
            }
        }

      if (mode == MEASURE)
        {
          total_space_width = spaces_so_far;

          if (total_space_width == 0)
            {
              justify_clusters (line, state);
              return;
            }
        }
    }

  state->remaining_width -= added_so_far;
}

typedef struct {
  NsPangoAttribute *attr;
  int x_offset;
  int y_offset;
} BaselineItem;

static void
collect_baseline_shift (ParaBreakState *state,
                        NsPangoItem      *item,
                        NsPangoItem      *prev,
                        int            *start_x_offset,
                        int            *start_y_offset,
                        int            *end_x_offset,
                        int            *end_y_offset)
{
  *start_x_offset = 0;
  *start_y_offset = 0;
  *end_x_offset = 0;
  *end_y_offset = 0;

  for (GSList *l = item->analysis.extra_attrs; l; l = l->next)
    {
      NsPangoAttribute *attr = l->data;

      if (attr->klass->type == NS_PANGO_ATTR_RISE)
        {
          int value = ((NsPangoAttrInt *)attr)->value;

          *start_y_offset += value;
          *end_y_offset -= value;
        }
      else if (attr->klass->type == NS_PANGO_ATTR_BASELINE_SHIFT)
        {
          if (attr->start_index == item->offset)
            {
              BaselineItem *entry;
              int value;

              entry = g_new0 (BaselineItem, 1);
              entry->attr = attr;
              state->baseline_shifts = g_list_prepend (state->baseline_shifts, entry);

              value = ((NsPangoAttrInt *)attr)->value;

              if (value > 1024 || value < -1024)
                {
                  entry->y_offset = value;
                  /* FIXME: compute an x_offset from value to italic angle */
                }
              else
                {
                  int superscript_x_offset = 0;
                  int superscript_y_offset = 0;
                  int subscript_x_offset = 0;
                  int subscript_y_offset = 0;


                  if (prev && prev->analysis.font)
                    {
                      hb_font_t *hb_font = ns_pango_font_get_hb_font (prev->analysis.font);
                      hb_ot_metrics_get_position (hb_font, HB_OT_METRICS_TAG_SUPERSCRIPT_EM_Y_OFFSET, &superscript_y_offset);
                      hb_ot_metrics_get_position (hb_font, HB_OT_METRICS_TAG_SUPERSCRIPT_EM_X_OFFSET, &superscript_x_offset);
                      hb_ot_metrics_get_position (hb_font, HB_OT_METRICS_TAG_SUBSCRIPT_EM_Y_OFFSET, &subscript_y_offset);
                      hb_ot_metrics_get_position (hb_font, HB_OT_METRICS_TAG_SUBSCRIPT_EM_X_OFFSET, &subscript_x_offset);
                    }

                  if (superscript_y_offset == 0)
                    superscript_y_offset = 5000;
                  if (subscript_y_offset == 0)
                    subscript_y_offset = 5000;

                  switch (value)
                    {
                    case NS_PANGO_BASELINE_SHIFT_NONE:
                      entry->x_offset = 0;
                      entry->y_offset = 0;
                      break;
                    case NS_PANGO_BASELINE_SHIFT_SUPERSCRIPT:
                      entry->x_offset = superscript_x_offset;
                      entry->y_offset = superscript_y_offset;
                      break;
                    case NS_PANGO_BASELINE_SHIFT_SUBSCRIPT:
                      entry->x_offset = subscript_x_offset;
                      entry->y_offset = -subscript_y_offset;
                      break;
                    default:
                      g_assert_not_reached ();
                    }
                }

              *start_x_offset += entry->x_offset;
              *start_y_offset += entry->y_offset;
            }

          if (attr->end_index == item->offset + item->length)
            {
              GList *t;

              for (t = state->baseline_shifts; t; t = t->next)
                {
                  BaselineItem *entry = t->data;

                  if (attr->start_index == entry->attr->start_index &&
                      attr->end_index == entry->attr->end_index &&
                      ((NsPangoAttrInt *)attr)->value == ((NsPangoAttrInt *)entry->attr)->value)
                    {
                      *end_x_offset -= entry->x_offset;
                      *end_y_offset -= entry->y_offset;
                    }

                  state->baseline_shifts = g_list_remove (state->baseline_shifts, entry);
                  g_free (entry);
                  break;
                }
              if (t == NULL)
                g_warning ("Baseline attributes mismatch\n");
            }
        }
    }
}

static void
apply_baseline_shift (NsPangoLayoutLine *line,
                       ParaBreakState  *state)
{
  int y_offset = 0;
  NsPangoItem *prev = NULL;

  for (GSList *l = line->runs; l; l = l->next)
    {
      NsPangoLayoutRun *run = l->data;
      NsPangoItem *item = run->item;
      int start_x_offset, end_x_offset;
      int start_y_offset, end_y_offset;

      if (item->analysis.font == NULL)
        {
          /* create_run() leaves these uninitialized */
          run->y_offset = 0;
          run->start_x_offset = 0;
          run->end_x_offset = 0;
          continue;
        }

      collect_baseline_shift (state, item, prev, &start_x_offset, &start_y_offset, &end_x_offset, &end_y_offset);

      y_offset += start_y_offset;

      run->y_offset = y_offset;
      run->start_x_offset = start_x_offset;
      run->end_x_offset = end_x_offset;

      y_offset += end_y_offset;

      prev = item;
    }
}

static void
ns_pango_layout_line_postprocess (NsPangoLayoutLine *line,
                               ParaBreakState  *state,
                               gboolean         wrapped)
{
  gboolean ellipsized = FALSE;
  
  DEBUG1 ("postprocessing line, %s", wrapped ? "wrapped" : "not wrapped");

  add_missing_hyphen (line, state, line->runs->data);
  DEBUG ("after hyphen addition", line, state);

  /* Truncate the logical-final whitespace in the line if we broke the line at it */
  if (wrapped)
    {
      int glued_chars = 0;
      GSList *last = line->runs;

      while (last->next && run_is_glued_to_previous (last->data))
        {
          glued_chars += ((NsPangoLayoutRun *) last->data)->item->num_chars;
          last = last->next;
        }
      zero_line_final_space (line, state, last->data, glued_chars);
    }

  DEBUG ("after removing final space", line, state);

  /* Reverse the runs */
  line->runs = g_slist_reverse (line->runs);

  apply_baseline_shift (line, state);

  /* Ellipsize the line if necessary */
  if (G_UNLIKELY (state->line_width >= 0 &&
                  should_ellipsize_current_line (line->layout, state)))
    {
      NsPangoShapeFlags shape_flags = NS_PANGO_SHAPE_NONE;

      if (ns_pango_context_get_round_glyph_positions (line->layout->context))
        shape_flags |= NS_PANGO_SHAPE_ROUND_POSITIONS;

      ellipsized = _ns_pango_layout_line_ellipsize (line, state->attrs, shape_flags, state->line_width);
    }

  /* Now convert logical to visual order */
  ns_pango_layout_line_reorder (line);

  DEBUG ("after reordering", line, state);

  /* Distribute extra space between words if justifying and line was wrapped */
  if (line->layout->justify && (wrapped || ellipsized || line->layout->justify_last_line))
    {
      /* if we ellipsized, we don't have remaining_width set */
      state->remaining_width = MAX (state->line_width - ns_pango_layout_line_get_width (line), 0);

      justify_words (line, state);
    }

  DEBUG ("after justification", line, state);

  line->layout->is_wrapped |= wrapped;
  line->layout->is_ellipsized |= ellipsized;
}

static void
ns_pango_layout_get_item_properties (NsPangoItem      *item,
                                  ItemProperties *properties)
{
  GSList *tmp_list = item->analysis.extra_attrs;

  properties->uline_single = FALSE;
  properties->uline_double = FALSE;
  properties->uline_low = FALSE;
  properties->uline_error = FALSE;
  properties->oline_single = FALSE;
  properties->strikethrough = FALSE;
  properties->showing_space = FALSE;
  properties->letter_spacing = 0;
  properties->word_spacing = 0;
  properties->shape_set = FALSE;
  properties->shape_ink_rect = NULL;
  properties->shape_logical_rect = NULL;
  properties->line_height = 0.0;
  properties->absolute_line_height = 0;
  properties->emphasis_room = 0;

  while (tmp_list)
    {
      NsPangoAttribute *attr = tmp_list->data;

      switch ((int) attr->klass->type)
        {
        case NS_PANGO_ATTR_UNDERLINE:
          switch ((NsPangoUnderline)(((NsPangoAttrInt *)attr)->value))
            {
            case NS_PANGO_UNDERLINE_NONE:
              break;
            case NS_PANGO_UNDERLINE_SINGLE:
            case NS_PANGO_UNDERLINE_SINGLE_LINE:
              properties->uline_single = TRUE;
              break;
            case NS_PANGO_UNDERLINE_DOUBLE:
            case NS_PANGO_UNDERLINE_DOUBLE_LINE:
              properties->uline_double = TRUE;
              break;
            case NS_PANGO_UNDERLINE_LOW:
              properties->uline_low = TRUE;
              break;
            case NS_PANGO_UNDERLINE_ERROR:
            case NS_PANGO_UNDERLINE_ERROR_LINE:
              properties->uline_error = TRUE;
              break;
            default:
              g_assert_not_reached ();
              break;
            }
          break;

        case NS_PANGO_ATTR_OVERLINE:
          switch ((NsPangoOverline)(((NsPangoAttrInt *)attr)->value))
            {
            case NS_PANGO_OVERLINE_NONE:
              break;
            case NS_PANGO_OVERLINE_SINGLE:
              properties->oline_single = TRUE;
              break;
            default:
              g_assert_not_reached ();
              break;
            }
          break;

        case NS_PANGO_ATTR_STRIKETHROUGH:
          properties->strikethrough = ((NsPangoAttrInt *)attr)->value;
          break;

        case NS_PANGO_ATTR_LETTER_SPACING:
          properties->letter_spacing = ((NsPangoAttrInt *)attr)->value;
          break;

        case NS_PANGO_ATTR_WORD_SPACING:
          properties->word_spacing = ((NsPangoAttrInt *)attr)->value;
          break;

        case NS_PANGO_ATTR_SHAPE:
          properties->shape_set = TRUE;
          properties->shape_logical_rect = &((NsPangoAttrShape *)attr)->logical_rect;
          properties->shape_ink_rect = &((NsPangoAttrShape *)attr)->ink_rect;
          break;

        case NS_PANGO_ATTR_LINE_HEIGHT:
          properties->line_height = ((NsPangoAttrFloat *)attr)->value;
          break;

        case NS_PANGO_ATTR_ABSOLUTE_LINE_HEIGHT:
          properties->absolute_line_height = ((NsPangoAttrInt *)attr)->value;
          break;

        case NS_PANGO_ATTR_EMPHASIS_ROOM:
          properties->emphasis_room = CLAMP (((NsPangoAttrInt *)attr)->value, -(1 << 28), 1 << 28);
          break;

        case NS_PANGO_ATTR_SHOW:
          properties->showing_space = (((NsPangoAttrInt *)attr)->value & NS_PANGO_SHOW_SPACES) != 0;
          break;

        default:
          break;
        }
      tmp_list = tmp_list->next;
    }
}

static int
next_cluster_start (NsPangoGlyphString *gs,
                    int               cluster_start)
{
  int i;

  i = cluster_start + 1;
  while (i < gs->num_glyphs)
    {
      if (gs->glyphs[i].attr.is_cluster_start)
        return i;

      i++;
    }

  return gs->num_glyphs;
}

static int
cluster_width (NsPangoGlyphString *gs,
               int               cluster_start)
{
  int i;
  int width;

  width = gs->glyphs[cluster_start].geometry.width;
  i = cluster_start + 1;
  while (i < gs->num_glyphs)
    {
      if (gs->glyphs[i].attr.is_cluster_start)
        break;

      width += gs->glyphs[i].geometry.width;
      i++;
    }

  return width;
}

static inline void
offset_y (NsPangoLayoutIter *iter,
          int             *y)
{
  *y += iter->line_extents[iter->line_index].baseline;
}

/* Sets up the iter for the start of a new cluster. cluster_start_index
 * is the byte index of the cluster start relative to the run.
 */
static void
update_cluster (NsPangoLayoutIter *iter,
                int              cluster_start_index)
{
  char             *cluster_text;
  NsPangoGlyphString *gs;
  int               cluster_length;

  iter->character_position = 0;

  gs = iter->run->glyphs;
  iter->cluster_width = cluster_width (gs, iter->cluster_start);
  iter->next_cluster_glyph = next_cluster_start (gs, iter->cluster_start);

  if (iter->ltr)
    {
      /* For LTR text, finding the length of the cluster is easy
       * since logical and visual runs are in the same direction.
       */
      if (iter->next_cluster_glyph < gs->num_glyphs)
        cluster_length = gs->log_clusters[iter->next_cluster_glyph] - cluster_start_index;
      else
        cluster_length = iter->run->item->length - cluster_start_index;
    }
  else
    {
      /* For RTL text, we have to scan backwards to find the previous
       * visual cluster which is the next logical cluster.
       */
      int i = iter->cluster_start;
      while (i > 0 && gs->log_clusters[i - 1] == cluster_start_index)
        i--;

      if (i == 0)
        cluster_length = iter->run->item->length - cluster_start_index;
      else
        cluster_length = gs->log_clusters[i - 1] - cluster_start_index;
    }

  cluster_text = iter->layout->text + iter->run->item->offset + cluster_start_index;
  iter->cluster_num_chars = ns_pango_utf8_strlen (cluster_text, cluster_length);

  if (iter->ltr)
    iter->index = cluster_text - iter->layout->text;
  else
    iter->index = g_utf8_prev_char (cluster_text + cluster_length) - iter->layout->text;
}

static void
update_run (NsPangoLayoutIter *iter,
            int              run_start_index)
{
  const Extents *line_ext = &iter->line_extents[iter->line_index];

  /* Note that in iter_new() the iter->run_width
   * is garbage but we don't use it since we're on the first run of
   * a line.
   */
  if (iter->run_list_link == iter->line->runs)
    iter->run_x = line_ext->logical_rect.x;
  else
    {
      iter->run_x += iter->end_x_offset + iter->run_width;
      if (iter->run)
        iter->run_x += iter->run->start_x_offset;
    }

  if (iter->run)
    {
      iter->run_width = ns_pango_glyph_string_get_width (iter->run->glyphs);
      iter->end_x_offset = iter->run->end_x_offset;
    }
  else
    {
      /* The empty run at the end of a line */
      iter->run_width = 0;
      iter->end_x_offset = 0;
    }

  if (iter->run)
    iter->ltr = (iter->run->item->analysis.level % 2) == 0;
  else
    iter->ltr = TRUE;

  iter->cluster_start = 0;
  iter->cluster_x = iter->run_x;

  if (iter->run)
    {
      update_cluster (iter, iter->run->glyphs->log_clusters[0]);
    }
  else
    {
      iter->cluster_width = 0;
      iter->character_position = 0;
      iter->cluster_num_chars = 0;
      iter->index = run_start_index;
    }
}

/**
 * ns_pango_layout_get_iter:
 * @layout: a `NsPangoLayout`
 *
 * Returns an iterator to iterate over the visual extents of the layout.
 *
 * Returns: (transfer full): the new `NsPangoLayoutIter`
 */
NsPangoLayoutIter*
ns_pango_layout_get_iter (NsPangoLayout *layout)
{
  NsPangoLayoutIter *iter;

  g_return_val_if_fail (NS_PANGO_IS_LAYOUT (layout), NULL);

  iter = g_slice_new (NsPangoLayoutIter);

  _ns_pango_layout_get_iter (layout, iter);

  return iter;
}

static void
layout_iter_start_line (NsPangoLayoutIter *iter,
                        GSList            *link,
                        int                line_index)
{
  NsPangoLayoutLine *line = ns_pango_layout_line_ref (link->data);

  ns_pango_layout_line_unref (iter->line);

  iter->line_list_link = link;
  iter->line = line;
  iter->run_list_link = line->runs;
  iter->run = line->runs ? line->runs->data : NULL;
  iter->line_index = line_index;

  update_run (iter, line->start_index);
}

static void
layout_iter_init (NsPangoLayoutIter *iter,
                  NsPangoLayout     *layout)
{
  NsPangoRectangle logical_rect;

  iter->layout = layout;
  iter->line = NULL;
  iter->line_extents = NULL;
  ns_pango_layout_get_extents_internal (layout,
                                     NULL,
                                     layout->width == -1 ? &logical_rect : NULL,
                                     &iter->line_extents);
  iter->layout_width = layout->width == -1 ? logical_rect.width : layout->width;

  layout_iter_start_line (iter, layout->lines, 0);
}

void
_ns_pango_layout_get_iter (NsPangoLayout    *layout,
                        NsPangoLayoutIter*iter)
{
  g_return_if_fail (NS_PANGO_IS_LAYOUT (layout));

  layout_iter_init (iter, g_object_ref (layout));
}

void
_ns_pango_layout_iter_destroy (NsPangoLayoutIter *iter)
{
  if (iter == NULL)
    return;

  g_free (iter->line_extents);
  ns_pango_layout_line_unref (iter->line);
  g_object_unref (iter->layout);
}

/**
 * ns_pango_layout_iter_free:
 * @iter: (nullable): a `NsPangoLayoutIter`, may be %NULL
 *
 * Frees an iterator that's no longer in use.
 **/
void
ns_pango_layout_iter_free (NsPangoLayoutIter *iter)
{
  if (iter == NULL)
    return;

  _ns_pango_layout_iter_destroy (iter);
  g_slice_free (NsPangoLayoutIter, iter);
}

/**
 * ns_pango_layout_iter_get_index:
 * @iter: a `NsPangoLayoutIter`
 *
 * Gets the current byte index.
 *
 * Note that iterating forward by char moves in visual order,
 * not logical order, so indexes may not be sequential. Also,
 * the index may be equal to the length of the text in the
 * layout, if on the %NULL run (see [method@Pango.LayoutIter.get_run]).
 *
 * Returns: current byte index
 */
int
ns_pango_layout_iter_get_index (NsPangoLayoutIter *iter)
{
  if (ITER_IS_INVALID (iter))
    return 0;

  return iter->index;
}

/* an inline-able version for local use */
static NsPangoLayoutLine*
_ns_pango_layout_iter_get_line (NsPangoLayoutIter *iter)
{
  return iter->line;
}

static NsPangoLayoutRun *
_ns_pango_layout_iter_get_run (NsPangoLayoutIter *iter)
{
  return iter->run;
}

/**
 * ns_pango_layout_iter_get_line_readonly:
 * @iter: a `NsPangoLayoutIter`
 *
 * Gets the current line for read-only access.
 *
 * This is a faster alternative to [method@Pango.LayoutIter.get_line],
 * but the user is not expected to modify the contents of the line
 * (glyphs, glyph widths, etc.).
 *
 * Returns: (transfer none) (nullable): the current line, that should not be
 *   modified
 *
 * Since: 1.16
 */
NsPangoLayoutLine*
ns_pango_layout_iter_get_line_readonly (NsPangoLayoutIter *iter)
{
  if (ITER_IS_INVALID (iter))
    return NULL;

  return iter->line;
}

/**
 * ns_pango_layout_iter_next_run:
 * @iter: a `NsPangoLayoutIter`
 *
 * Moves @iter forward to the next run in visual order.
 *
 * If @iter was already at the end of the layout, returns %FALSE.
 *
 * Returns: whether motion was possible
 */
gboolean
ns_pango_layout_iter_next_run (NsPangoLayoutIter *iter)
{
  int next_run_start; /* byte index */
  GSList *next_link;

  if (ITER_IS_INVALID (iter))
    return FALSE;

  if (iter->run == NULL)
    return ns_pango_layout_iter_next_line (iter);

  next_link = iter->run_list_link->next;

  if (next_link == NULL)
    {
      /* Moving on to the zero-width "virtual run" at the end of each
       * line
       */
      next_run_start = iter->run->item->offset + iter->run->item->length;
      iter->run = NULL;
      iter->run_list_link = NULL;
    }
  else
    {
      iter->run_list_link = next_link;
      iter->run = iter->run_list_link->data;
      next_run_start = iter->run->item->offset;
    }

  update_run (iter, next_run_start);

  return TRUE;
}

/**
 * ns_pango_layout_iter_next_line:
 * @iter: a `NsPangoLayoutIter`
 *
 * Moves @iter forward to the start of the next line.
 *
 * If @iter is already on the last line, returns %FALSE.
 *
 * Returns: whether motion was possible
 */
gboolean
ns_pango_layout_iter_next_line (NsPangoLayoutIter *iter)
{
  GSList *next_link;

  if (ITER_IS_INVALID (iter))
    return FALSE;

  next_link = iter->line_list_link->next;

  if (next_link == NULL)
    return FALSE;

  layout_iter_start_line (iter, next_link, iter->line_index + 1);

  return TRUE;
}

/**
 * ns_pango_layout_iter_get_run_extents:
 * @iter: a `NsPangoLayoutIter`
 * @ink_rect: (out) (optional): rectangle to fill with ink extents
 * @logical_rect: (out) (optional): rectangle to fill with logical extents
 *
 * Gets the extents of the current run in layout coordinates.
 *
 * Layout coordinates have the origin at the top left of the entire layout.
 */
void
ns_pango_layout_iter_get_run_extents (NsPangoLayoutIter *iter,
                                   NsPangoRectangle  *ink_rect,
                                   NsPangoRectangle  *logical_rect)
{
  if (G_UNLIKELY (!ink_rect && !logical_rect))
    return;

  if (ITER_IS_INVALID (iter))
    return;

  if (iter->run)
    {
      ns_pango_layout_run_get_extents_and_height (iter->run, ink_rect, logical_rect, NULL, NULL);

      if (ink_rect)
        {
          offset_y (iter, &ink_rect->y);
          ink_rect->x += iter->run_x;
        }

      if (logical_rect)
        {
          offset_y (iter, &logical_rect->y);
          logical_rect->x += iter->run_x;
        }
    }
  else
    {
      if (iter->line->runs)
        {
          /* The empty run at the end of a non-empty line */
          NsPangoLayoutRun *run = g_slist_last (iter->line->runs)->data;
          ns_pango_layout_run_get_extents_and_height (run, ink_rect, logical_rect, NULL, NULL);
        }
      else
        {
          NsPangoRectangle r;

          ns_pango_layout_get_empty_extents_and_height_at_index (iter->layout, 0, &r, FALSE, NULL);

          if (ink_rect)
            *ink_rect = r;

          if (logical_rect)
            *logical_rect = r;
        }

      if (ink_rect)
        {
          offset_y (iter, &ink_rect->y);
          ink_rect->x = iter->run_x;
          ink_rect->width = 0;
        }

      if (logical_rect)
        {
          offset_y (iter, &logical_rect->y);
          logical_rect->x = iter->run_x;
          logical_rect->width = 0;
        }
    }
}

/**
 * ns_pango_layout_iter_get_line_extents:
 * @iter: a `NsPangoLayoutIter`
 * @ink_rect: (out) (optional): rectangle to fill with ink extents
 * @logical_rect: (out) (optional): rectangle to fill with logical extents
 *
 * Obtains the extents of the current line.
 *
 * Extents are in layout coordinates (origin is the top-left corner
 * of the entire `NsPangoLayout`). Thus the extents returned by this
 * function will be the same width/height but not at the same x/y
 * as the extents returned from [method@Pango.LayoutLine.get_extents].
 */
void
ns_pango_layout_iter_get_line_extents (NsPangoLayoutIter *iter,
                                    NsPangoRectangle  *ink_rect,
                                    NsPangoRectangle  *logical_rect)
{
  const Extents *ext;

  if (ITER_IS_INVALID (iter))
    return;

  ext = &iter->line_extents[iter->line_index];

  if (ink_rect)
    {
      get_line_extents_layout_coords (iter->layout, iter->line,
                                      iter->layout_width,
                                      ext->logical_rect.y,
                                      NULL,
                                      ink_rect,
                                      NULL);
    }

  if (logical_rect)
    *logical_rect = ext->logical_rect;
}

/**
 * ns_pango_layout_iter_get_line_yrange:
 * @iter: a `NsPangoLayoutIter`
 * @y0_: (out) (optional): start of line
 * @y1_: (out) (optional): end of line
 *
 * Divides the vertical space in the `NsPangoLayout` being iterated over
 * between the lines in the layout, and returns the space belonging to
 * the current line.
 *
 * A line's range includes the line's logical extents. plus half of the
 * spacing above and below the line, if [method@Pango.Layout.set_spacing]
 * has been called to set layout spacing. The Y positions are in layout
 * coordinates (origin at top left of the entire layout).
 *
 * Note: Since 1.44, Pango uses line heights for placing lines, and there
 * may be gaps between the ranges returned by this function.
 */
void
ns_pango_layout_iter_get_line_yrange (NsPangoLayoutIter *iter,
                                   int             *y0,
                                   int             *y1)
{
  const Extents *ext;
  int half_spacing;

  if (ITER_IS_INVALID (iter))
    return;

  ext = &iter->line_extents[iter->line_index];

  half_spacing = iter->layout->spacing / 2;

  /* Note that if layout->spacing is odd, the remainder spacing goes
   * above the line (this is pretty arbitrary of course)
   */

  if (y0)
    {
      /* No spacing above the first line */

      if (iter->line_index == 0)
        *y0 = ext->logical_rect.y;
      else
        *y0 = ext->logical_rect.y - (iter->layout->spacing - half_spacing);
    }

  if (y1)
    {
      /* No spacing below the last line */
      if (iter->line_index == iter->layout->line_count - 1)
        *y1 = ext->logical_rect.y + ext->logical_rect.height;
      else
        *y1 = ext->logical_rect.y + ext->logical_rect.height + half_spacing;
    }
}

/**
 * ns_pango_layout_iter_get_baseline:
 * @iter: a `NsPangoLayoutIter`
 *
 * Gets the Y position of the current line's baseline, in layout
 * coordinates.
 *
 * Layout coordinates have the origin at the top left of the entire layout.
 *
 * Returns: baseline of current line
 */
int
ns_pango_layout_iter_get_baseline (NsPangoLayoutIter *iter)
{
  if (ITER_IS_INVALID (iter))
    return 0;

  return iter->line_extents[iter->line_index].baseline;
}
