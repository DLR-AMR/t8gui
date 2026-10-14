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

#include "t8gui_worker.hxx"

#include <t8_schemes/t8_default/t8_default.hxx>
#include <t8_schemes/t8_standalone/t8_standalone.hxx>
#include <t8_schemes/t8_subelement/t8_subelement.hxx>

namespace
{

constexpr const char *scheme_names[3] = { "default", "standalone", "subelement" };

constexpr const char *eclass_names[T8_ECLASS_COUNT]
  = { "vertex", "line", "quad", "triangle", "hex", "tet", "prism", "pyramid" };

}  // namespace

const char *
t8gui_scheme_name (t8gui_scheme_kind kind)
{
  return scheme_names[static_cast<int> (kind)];
}

bool
t8gui_scheme_from_name (const std::string &name, t8gui_scheme_kind &kind)
{
  for (int i = 0; i < 3; ++i) {
    if (name == scheme_names[i]) {
      kind = static_cast<t8gui_scheme_kind> (i);
      return true;
    }
  }
  return false;
}

const char *
t8gui_eclass_name (t8_eclass_t eclass)
{
  return 0 <= eclass && eclass < T8_ECLASS_COUNT ? eclass_names[eclass] : "invalid";
}

bool
t8gui_eclass_from_name (const std::string &name, t8_eclass_t &eclass)
{
  for (int i = 0; i < T8_ECLASS_COUNT; ++i) {
    if (name == eclass_names[i]) {
      eclass = static_cast<t8_eclass_t> (i);
      return true;
    }
  }
  return false;
}

const t8_scheme *
t8gui_worker::scheme (t8gui_scheme_kind kind)
{
  const int index = static_cast<int> (kind);
  if (schemes[index] == nullptr) {
    switch (kind) {
    case t8gui_scheme_kind::default_scheme:
      schemes[index] = t8_scheme_new_default ();
      break;
    case t8gui_scheme_kind::standalone:
      schemes[index] = t8_scheme_new_standalone ();
      break;
    case t8gui_scheme_kind::subelement:
      schemes[index] = t8_scheme_new_subelement ();
      break;
    }
  }
  return schemes[index];
}

const t8_scheme *
t8gui_worker::scheme_reference (t8gui_scheme_kind kind)
{
  const t8_scheme *result = scheme (kind);
  result->ref ();
  return result;
}

t8gui_object *
t8gui_worker::find (int id)
{
  const auto it = objects.find (id);
  return it == objects.end () ? nullptr : &it->second;
}

t8gui_object &
t8gui_worker::add (t8gui_object &&object)
{
  object.id = next_id++;
  const int id = object.id;
  auto [it, inserted] = objects.emplace (id, std::move (object));
  return it->second;
}

void
t8gui_worker::remove (int id)
{
  t8gui_object *object = find (id);
  if (object == nullptr) {
    return;
  }
  if (object->forest != nullptr) {
    t8_forest_unref (&object->forest);
  }
  if (object->cmesh != nullptr) {
    t8_cmesh_unref (&object->cmesh);
  }
  objects.erase (id);
}

void
t8gui_worker::release_all ()
{
  /* Forests first: they hold references to cmeshes and schemes. */
  for (auto &[id, object] : objects) {
    if (object.forest != nullptr) {
      t8_forest_unref (&object.forest);
    }
  }
  for (auto &[id, object] : objects) {
    if (object.cmesh != nullptr) {
      t8_cmesh_unref (&object.cmesh);
    }
  }
  objects.clear ();
  for (const t8_scheme *&s : schemes) {
    if (s != nullptr) {
      s->unref ();
      s = nullptr;
    }
  }
}

t8gui_json
t8gui_object_meta (const t8gui_object &object)
{
  return t8gui_json {
    { "id", object.id },         { "kind", object.kind == t8gui_object_kind::cmesh ? "cmesh" : "forest" },
    { "name", object.name },     { "parent", object.parent },
    { "source", object.source }, { "info", object.info }
  };
}
