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

/** \file t8gui_worker_main.cxx
 * Entry point of the t8code compute worker.
 */

#include <t8.h>
#include <t8_cmesh/t8_cmesh.h>
#include <t8_cmesh/t8_cmesh_io/t8_cmesh_readmshfile.h>
#include <t8_forest/t8_forest_general.h>
#include <t8_schemes/t8_default/t8_default.hxx>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

/** Read a msh file, build a uniform forest and print local/global counts. Used to check an installation. */
static int
t8gui_selftest (const char *msh_file, int dim, int level)
{
  std::string prefix (msh_file);
  if (prefix.size () > 4 && prefix.compare (prefix.size () - 4, 4, ".msh") == 0) {
    prefix.resize (prefix.size () - 4);
  }

  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  t8_cmesh_from_msh_file (&cmesh, prefix.c_str (), 0, sc_MPI_COMM_WORLD, dim, 0, 0);
  if (cmesh == NULL) {
    t8_global_errorf ("Could not read %s\n", msh_file);
    return EXIT_FAILURE;
  }
  const t8_gloidx_t num_trees = t8_cmesh_get_num_trees (cmesh);

  t8_forest_t forest = t8_forest_new_uniform (cmesh, t8_scheme_new_default (), level, 0, sc_MPI_COMM_WORLD);
  int mpirank, mpisize;
  sc_MPI_Comm_rank (sc_MPI_COMM_WORLD, &mpirank);
  sc_MPI_Comm_size (sc_MPI_COMM_WORLD, &mpisize);
  t8_global_productionf ("selftest: %lld trees, level %d, %lld global elements on %d ranks\n",
                         static_cast<long long> (num_trees), level,
                         static_cast<long long> (t8_forest_get_global_num_leaf_elements (forest)), mpisize);
  std::printf ("[rank %d] local elements: %ld, first global id: %lld\n", mpirank,
               static_cast<long> (t8_forest_get_local_num_leaf_elements (forest)),
               static_cast<long long> (t8_forest_get_first_local_leaf_element_id (forest)));
  t8_forest_unref (&forest);
  return EXIT_SUCCESS;
}

int
main (int argc, char **argv)
{
  int mpiret = sc_MPI_Init (&argc, &argv);
  SC_CHECK_MPI (mpiret);
  sc_init (sc_MPI_COMM_WORLD, 0, 1, NULL, SC_LP_ESSENTIAL);
  t8_init (SC_LP_PRODUCTION);

  int status = EXIT_FAILURE;
  if (argc == 5 && std::strcmp (argv[1], "--selftest") == 0) {
    status = t8gui_selftest (argv[2], std::atoi (argv[3]), std::atoi (argv[4]));
  }
  else {
    t8_global_errorf ("Usage: %s --selftest <file.msh> <dim> <level>\n", argv[0]);
  }

  sc_finalize ();
  mpiret = sc_MPI_Finalize ();
  SC_CHECK_MPI (mpiret);
  return status;
}
