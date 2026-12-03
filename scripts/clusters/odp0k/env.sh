#!/usr/bin/env zsh

# Made for odp0k
# Assumes GCC module has been installed on path

source /usr/share/Modules/init/zsh
module purge
module use ~/.modules/modfiles
module use /global/modules/modfiles
module purge
module load mpi/openmpi-x86_64
module load veloc
module load DynamoRIO/11.92.2
module load likwid/5.5.2
module load mpiP/3.6.0

# Parallel-NetCDF (miniWeather output), built from source into the user's home
export PNETCDF_HOME=/home/jacob/.local/pnetcdf
