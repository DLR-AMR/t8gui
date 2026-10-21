/*
  This file is part of t8gui, a web-based GUI for t8code.

  t8gui is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  t8gui is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with t8gui; if not, write to the Free Software Foundation, Inc.,
  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

/** \file t8gui_params.hxx
 * Parameter lists of the catalogs the GUI builds its forms from (example cmeshes, element data): their description
 * for the GUI and the validation of given values on rank 0.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <string>
#include <vector>

/** The type of a parameter. */
enum class t8gui_param_type { integer, real, boolean, eclass, text };

/** One parameter of a catalog entry. */
struct t8gui_param_spec
{
  const char *name;
  const char *label;
  t8gui_param_type type;
  double default_value; /**< For eclass parameters: the default eclass. */
  double min_value;
  double max_value;
  std::vector<t8_eclass_t> choices; /**< Allowed eclasses. */
  const char *default_text = "";    /**< Default of a text parameter. */
};

/** An integer parameter in [\a min, \a max]. */
t8gui_param_spec
t8gui_int_param (const char *name, const char *label, int def, int min, int max);

/** A real parameter in [\a min, \a max]. */
t8gui_param_spec
t8gui_real_param (const char *name, const char *label, double def, double min, double max);

/** A boolean parameter. */
t8gui_param_spec
t8gui_bool_param (const char *name, const char *label, bool def);

/** The element class parameter "eclass", one of \a choices. */
t8gui_param_spec
t8gui_eclass_param (t8_eclass_t default_eclass, const std::vector<t8_eclass_t> &choices);

/** A text parameter, e.g. code. */
t8gui_param_spec
t8gui_text_param (const char *name, const char *label, const char *default_text);

/** The parameters as sent to the GUI: [{name, label, type ("int", "real", "bool", "eclass", "text"), default, min, max,
 * choices}]. */
t8gui_json
t8gui_params_describe (const std::vector<t8gui_param_spec> &params);

/** Validate given values and fill in defaults. Non-collective.
 * \param [in]     params  The parameters.
 * \param [in,out] values  {name: value}; on success, exactly the parameters with valid values.
 * \param [out]    error   Reason for rejection.
 */
bool
t8gui_params_validate (const std::vector<t8gui_param_spec> &params, t8gui_json &values, std::string &error);
