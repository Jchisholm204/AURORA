# DynamoRIO client for per-page access timelines (see page_timeline.c)
# Built by profilers/dynamorio.zsh against the DynamoRIO module install.

cmake_minimum_required(VERSION 3.14)
project(page_timeline C)

find_package(DynamoRIO REQUIRED)

add_library(page_timeline SHARED page_timeline.c)
configure_DynamoRIO_client(page_timeline)
use_DynamoRIO_extension(page_timeline drmgr)
use_DynamoRIO_extension(page_timeline drreg)
use_DynamoRIO_extension(page_timeline drutil)
use_DynamoRIO_extension(page_timeline drx)
