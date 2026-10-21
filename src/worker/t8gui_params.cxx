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

#include "t8gui_params.hxx"

#include <algorithm>
#include <cmath>

namespace
{

/** Longest accepted text parameter, in bytes. */
constexpr size_t max_text_size = 1 << 20;

}  // namespace

t8gui_param_spec
t8gui_int_param (const char *name, const char *label, int def, int min, int max)
{
  return { name,
           label,
           t8gui_param_type::integer,
           static_cast<double> (def),
           static_cast<double> (min),
           static_cast<double> (max),
           {} };
}

t8gui_param_spec
t8gui_real_param (const char *name, const char *label, double def, double min, double max)
{
  return { name, label, t8gui_param_type::real, def, min, max, {} };
}

t8gui_param_spec
t8gui_bool_param (const char *name, const char *label, bool def)
{
  return { name, label, t8gui_param_type::boolean, def ? 1.0 : 0.0, 0, 1, {} };
}

t8gui_param_spec
t8gui_eclass_param (t8_eclass_t default_eclass, const std::vector<t8_eclass_t> &choices)
{
  return { "eclass", "Element class", t8gui_param_type::eclass, static_cast<double> (default_eclass), 0, 0, choices };
}

t8gui_param_spec
t8gui_text_param (const char *name, const char *label, const char *default_text)
{
  return { name, label, t8gui_param_type::text, 0, 0, 0, {}, default_text };
}

t8gui_json
t8gui_params_describe (const std::vector<t8gui_param_spec> &params)
{
  t8gui_json described = t8gui_json::array ();
  for (const t8gui_param_spec &ps : params) {
    t8gui_json param = { { "name", ps.name }, { "label", ps.label } };
    switch (ps.type) {
    case t8gui_param_type::integer:
      param["type"] = "int";
      param["default"] = static_cast<int> (ps.default_value);
      param["min"] = static_cast<int> (ps.min_value);
      param["max"] = static_cast<int> (ps.max_value);
      break;
    case t8gui_param_type::real:
      param["type"] = "real";
      param["default"] = ps.default_value;
      param["min"] = ps.min_value;
      param["max"] = ps.max_value;
      break;
    case t8gui_param_type::boolean:
      param["type"] = "bool";
      param["default"] = ps.default_value != 0.0;
      break;
    case t8gui_param_type::eclass: {
      param["type"] = "eclass";
      param["default"] = t8gui_eclass_name (static_cast<t8_eclass_t> (ps.default_value));
      t8gui_json choices = t8gui_json::array ();
      for (const t8_eclass_t eclass : ps.choices) {
        choices.push_back (t8gui_eclass_name (eclass));
      }
      param["choices"] = choices;
      break;
    }
    case t8gui_param_type::text:
      param["type"] = "text";
      param["default"] = ps.default_text;
      break;
    }
    described.push_back (param);
  }
  return described;
}

bool
t8gui_params_validate (const std::vector<t8gui_param_spec> &params, t8gui_json &values, std::string &error)
{
  if (values.is_null ()) {
    values = t8gui_json::object ();
  }
  if (!values.is_object ()) {
    error = "params must be an object";
    return false;
  }
  t8gui_json normalized = t8gui_json::object ();
  for (const t8gui_param_spec &ps : params) {
    const bool given = values.contains (ps.name);
    const t8gui_json &value = given ? values[ps.name] : t8gui_json ();
    const std::string where = std::string ("parameter '") + ps.name + "'";
    switch (ps.type) {
    case t8gui_param_type::integer: {
      if (!given) {
        normalized[ps.name] = static_cast<int> (ps.default_value);
        break;
      }
      if (!value.is_number ()) {
        error = where + " must be an integer";
        return false;
      }
      const double v = value.get<double> ();
      if (v != std::floor (v) || v < ps.min_value || v > ps.max_value) {
        error = where + " must be an integer in [" + std::to_string (static_cast<int> (ps.min_value)) + ", "
                + std::to_string (static_cast<int> (ps.max_value)) + "]";
        return false;
      }
      normalized[ps.name] = static_cast<int> (v);
      break;
    }
    case t8gui_param_type::real: {
      if (!given) {
        normalized[ps.name] = ps.default_value;
        break;
      }
      if (!value.is_number () || !std::isfinite (value.get<double> ()) || value.get<double> () < ps.min_value
          || value.get<double> () > ps.max_value) {
        error = where + " must be a number in [" + std::to_string (ps.min_value) + ", " + std::to_string (ps.max_value)
                + "]";
        return false;
      }
      normalized[ps.name] = value.get<double> ();
      break;
    }
    case t8gui_param_type::boolean:
      if (!given) {
        normalized[ps.name] = ps.default_value != 0.0;
        break;
      }
      if (!value.is_boolean ()) {
        error = where + " must be true or false";
        return false;
      }
      normalized[ps.name] = value.get<bool> ();
      break;
    case t8gui_param_type::eclass: {
      if (!given) {
        normalized[ps.name] = t8gui_eclass_name (static_cast<t8_eclass_t> (ps.default_value));
        break;
      }
      t8_eclass_t eclass;
      if (!value.is_string () || !t8gui_eclass_from_name (value.get<std::string> (), eclass)
          || std::find (ps.choices.begin (), ps.choices.end (), eclass) == ps.choices.end ()) {
        error = where + " is not an allowed element class";
        return false;
      }
      normalized[ps.name] = t8gui_eclass_name (eclass);
      break;
    }
    case t8gui_param_type::text:
      if (!given) {
        normalized[ps.name] = ps.default_text;
        break;
      }
      if (!value.is_string () || value.get<std::string> ().size () > max_text_size) {
        error = where + " must be a text of at most " + std::to_string (max_text_size) + " bytes";
        return false;
      }
      normalized[ps.name] = value;
      break;
    }
  }
  values = normalized;
  return true;
}
